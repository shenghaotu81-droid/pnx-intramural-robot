// 正式主程序：进场找 MARK、跟随投放、对正后找 TAG、后退扫 RFID。
#include "actions_config_loader.hpp"
#include "adapter/adapter.hpp"
#include "adapter/config_loader.hpp"
#include "app_config_loader.hpp"
#include "camera/camera.hpp"
#include "camera/config_loader.hpp"
#include "controller/config_loader.hpp"
#include "controller/yaw_filter.hpp"
#include "display/display.hpp"
#include "gyro/config_loader.hpp"
#include "gyro/gyro.hpp"
#include "limits.hpp"
#include "serial/config_loader.hpp"
#include "serial/serial.hpp"
#include "speed_sender.hpp"
#include "src/auto_log.hpp"
#include "src/round.hpp"
#include "state_machine.hpp"
#include "vision/pipeline.hpp"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>

namespace
{
    using adapter::Target;
    using app::Action;
    using app::Clock;
    using app::DeliverState;
    using app::Round;
    using app::Seconds;
    using app::Stage;

    // 阶段、动作与屏显名一一对应。切阶段时重新取本帧要执行的动作。
    struct Step
    {
        Target target;
        std::optional<Action> action; // 直行直接给速度
        const char *name;
    };

    const Step &step_for(Stage stage)
    {
        // 顺序与 Stage 一致。进场搜索和丢检后的搜索共用动作，计时各自从头开始。
        static constexpr Step steps[] = {
            {Target::Mark, std::nullopt, "ENTER_DRIVE_MARK"},
            {Target::Mark, Action::SearchRotate, "ENTER_SEARCH_MARK"},
            {Target::Mark, Action::Follow, "FOLLOW_MARK"},
            {Target::Mark, Action::SearchRotate, "SEARCH_MARK"},
            {Target::Mark, Action::SearchRotate, "REALIGN_MARK"},
            {Target::Mark, Action::SearchLateral, "LATERAL_SEARCH_MARK"},
            {Target::Mark, Action::Align, "EXIT_ALIGN_MARK"},
            {Target::Tag, Action::SearchLateral, "EXIT_LATERAL_TAG"},
            {Target::Tag, Action::SearchRotate, "EXIT_SEARCH_TAG"},
            {Target::Tag, Action::Follow, "EXIT_FOLLOW_TAG"},
            {Target::Tag, Action::Align, "EXIT_ALIGN_TAG"},
            {Target::Tag, Action::Backup, "BACKUP"},
        };
        return steps[static_cast<std::size_t>(stage)];
    }

    const char *mode_name(serial::Mode mode)
    {
        return mode == serial::Mode::Auto ? "Auto" : mode == serial::Mode::Manual ? "Manual" : "Fault";
    }

    // 转移事件只记录已经发生的变化，不另判阈值。
    void log_transition(app::AutoLog &log, Stage from, Stage to, const char *reason)
    {
        if (from != to)
            log.event("Stage", step_for(from).name, step_for(to).name, reason);
    }

    // 投放消息。切出 Auto 由主循环处理，退出段不再接受投放状态转移。
    void handle_delivery(Round &round, serial::Serial &link, const serial::Message &message,
                         app::AutoLog &log)
    {
        // 先记录串口库交付的消息，退出段收到的迟到事件也可查。
        if (const auto *event = std::get_if<serial::EventReported>(&message))
        {
            const char *name = event->event == serial::Event::Deliverable ? "Deliverable"
                             : event->event == serial::Event::CannotDeliver ? "CannotDeliver"
                             : "Delivered";
            log.event(name);
        }
        else if (std::holds_alternative<serial::ActionAcked>(message))
            log.event("ActionAcked");
        else if (std::holds_alternative<serial::ActionFailed>(message))
            log.event("ActionFailed");

        if (round.stage >= Stage::ExitAlignMark)
            return;

        if (const auto *event = std::get_if<serial::EventReported>(&message))
        {
            // 进场直行尚未首发投放，迟到的完成事件不能跳过进场。
            if (round.stage == Stage::EnterDriveMark && event->event == serial::Event::Delivered)
                return;
            round.deliverable = event->event == serial::Event::Deliverable;
            if (round.deliverable)
                return;

            // CannotDeliver 终止等待。Delivered 早于 ACK 或晚于超时都直接进入退出段。
            link.cancel_pending_action();
            round.delivery = DeliverState::WaitWindow;
            round.window_frames = 0;
            if (event->event == serial::Event::Delivered)
            {
                const auto from = round.stage;
                round.enter(Stage::ExitAlignMark, Clock::now());
                log_transition(log, from, round.stage, "Delivered");
            }
        }
        else if (round.delivery == DeliverState::WaitAck)
        {
            // 正式入口只发 Deliver。迟到的动作结果不能重启已经结束的等待。
            if (std::holds_alternative<serial::ActionAcked>(message))
            {
                round.ack_at = Clock::now();
                round.delivery = DeliverState::WaitDelivered;
            }
            else if (std::holds_alternative<serial::ActionFailed>(message))
                round.delivery = DeliverState::WaitWindow;
        }
    }

    // 观测配对。只认本帧唯一的有效位姿。出口 ID 由 pose.yaml 的白名单筛选。
    const mark::pose::PoseObservation *measured_pose(const mark::PipelineOutput &out,
                                                     const camera::Frame &frame, Target target)
    {
        const auto same_frame = [&](const mark::pose::CaptureStamp &stamp)
        {
            return stamp.frame_id_ == frame.frame_id && stamp.received_us_ == frame.timestamp_us;
        };
        if (target == Target::Mark)
        {
            const auto &tracks = out.tracking.tracks_;
            if (tracks.empty() || tracks.front().state_ != mark::tracking::TrackState::Measured ||
                !same_frame(tracks.front().last_measurement_stamp_))
                return nullptr;
        }

        const char *source = target == Target::Mark ? "MARK" : "APRILTAG";
        const mark::pose::PoseObservation *result = nullptr;
        for (const auto &pose : out.poses)
        {
            if (pose.source_ != source || !pose.estimate_ || !same_frame(pose.stamp_))
                continue;
            if (result)
                return nullptr;
            result = &pose;
        }
        return result;
    }

    // MARK 位置和表观速度取 G4。预测可继续跟随，只有实测才填姿态和检出时刻。
    app::TargetObservation observation(Target target, const mark::PipelineOutput &out,
                                       const mark::pose::PoseObservation *pose)
    {
        app::TargetObservation obs;
        if (target == Target::Mark && !out.tracking.tracks_.empty())
        {
            const auto &track = out.tracking.tracks_.front();
            obs.position_camera = track.position_m_;
            obs.velocity_camera = track.velocity_mps_;
        }
        if (pose)
        {
            obs.rvec = pose->estimate_->pose_.rvec_;
            obs.stamp_us = pose->stamp_.received_us_;
            if (target == Target::Tag)
                obs.position_camera = pose->estimate_->pose_.t_m_;
        }
        return obs;
    }

    // 投放满帧时当帧发一次。清零后重数，等 ACK 期间由串口库重发。
    void send_deliver(Round &round, serial::Serial &link, app::AutoLog &log)
    {
        round.window_frames = 0;
        try
        {
            link.send_action(serial::Action::Deliver);
            round.delivery = DeliverState::WaitAck;
            log.event("Deliver");
        }
        catch (const std::runtime_error &)
        {
            // 首发失败不进入等待，本帧照常下发跟随速度。
            log.event("DeliverSendFailed");
        }
    }

    // 显示只读本帧数据。MARK 尚未建轨时也可看检测框，TAG 角点按位姿的检测序号取。
    void show_target(display::DisplayInput &view, const mark::Pipeline &pipeline,
                     const mark::PipelineOutput &out, const mark::pose::PoseObservation *pose,
                     Target target, const controller::CurrentState &current)
    {
        if (target == Target::Mark)
        {
            if (!out.tracking.tracks_.empty())
            {
                const auto state = out.tracking.tracks_.front().state_;
                view.track_state =
                    state == mark::tracking::TrackState::Measured ? "MEASURED" : "COAST";
            }
            const auto &detections = pipeline.last_detection().detections_;
            if (pose)
                view.target_quad = detections[pose->detection_index_].corners_;
            else if (detections.size() == 1)
                view.target_quad = detections.front().corners_;
        }
        else if (pose)
        {
            const auto &corners = pipeline.last_tag_detection()[pose->detection_index_].corners_;
            auto &quad = view.target_quad.emplace();
            for (std::size_t i = 0; i < quad.size(); ++i)
                quad[i] = cv::Point2f(corners[i]);
        }
        if (current.target_position)
            view.target_position =
                cv::Vec2d(current.target_position->x, current.target_position->y);
        if (current.target_velocity)
            view.target_velocity =
                cv::Vec2d(current.target_velocity->x, current.target_velocity->y);
    }

    void run()
    {
        // 1. 组装组件。串口先于发送线程构造，退出时先回收线程。
        const std::filesystem::path dir("/root/config");
        const auto config = app::load_app_config(dir / "app.yaml");
        const auto adapter_config = adapter::load_adapter_config(dir / "adapter.yaml");
        const adapter::Adapter preview_adapter(adapter_config); // 非 Auto 预览只做坐标转换
        const auto actions_config = app::load_actions_config(dir / "actions.yaml");
        const auto control_config = controller::load_controller_config(dir / "controller.yaml");
        app::StateMachine actions(actions_config, adapter_config, control_config);
        const controller::Controller motion_controller(control_config); // 保角与 RFID 对位共用控制增益
        camera::Camera cam(camera::load_camera_config(dir / "camera.yaml"));
        mark::Pipeline pipeline(dir);
        std::optional<display::Display> screen;
        if (config.display_enabled)
            screen.emplace();

        serial::Serial link(serial::load_serial_config(dir / "serial.yaml"));
        app::SpeedSender sender([&](const serial::VelocityCommand &v) { link.send_velocity(v); });
        sender.start();

        // 上电保持静止校准一次。初始化失败只停用本次运行的陀螺，零速发送照常。
        std::optional<gyro::Gyro> imu;
        try
        {
            imu.emplace(gyro::load_gyro_config(dir / "gyro.yaml"));
            imu->calibrate();
        }
        catch (const std::exception &error)
        {
            imu.reset();
            std::fprintf(stderr, "GYRO_UNAVAILABLE: %s\n", error.what());
        }

        app::AutoLog log(config.log_enabled, dir);
        serial::Mode mode = serial::Mode::Manual;
        Round round;
        serial::VelocityCommand last_sent{};
        Clock::time_point valid_until{};
        const auto lifetime = std::chrono::duration_cast<Clock::duration>(
            Seconds(config.camera_failure_timeout_s));
        std::optional<std::int64_t> previous_us;

        // 2. 读帧前和处理后各排空一次串口。同批消息按到达顺序处理，保留换轮后的事件。
        std::optional<serial::VelocityFeedback> feedback;
        Clock::time_point feedback_at{}; // 主循环取出本轮最后一条反馈的时刻
        const auto poll = [&]()
        {
            bool new_round = false;
            while (const auto message = link.poll())
            {
                if (const auto *change = std::get_if<serial::ModeChanged>(&*message))
                {
                    if (change->mode == mode)
                        continue;
                    const auto previous = mode;
                    mode = change->mode;
                    last_sent = {};
                    round.follow_history = false;
                    sender.set_velocity({});
                    if (mode != serial::Mode::Auto)
                    {
                        link.cancel_pending_action();
                        log.end(mode_name(mode));
                        continue;
                    }

                    // 仅非 Auto → Auto 复位。换检测目标时保留动作库的航向与定位。
                    log.begin(mode_name(previous));
                    new_round = true;
                    pipeline.reset();
                    actions.reset();
                    app::start_round(round, Clock::now(), config);
                    previous_us.reset();
                    feedback.reset();
                }
                else if (const auto *v = std::get_if<serial::VelocityFeedback>(&*message))
                {
                    feedback = *v;
                    if (log.recording())
                        feedback_at = Clock::now();
                }
                else if (mode == serial::Mode::Auto)
                    handle_delivery(round, link, *message, log);
            }
            if (mode == serial::Mode::Auto && round.delivery == DeliverState::WaitDelivered &&
                Clock::now() - round.ack_at >= Seconds(config.delivered_timeout_s))
            {
                round.delivery = DeliverState::WaitWindow;
                log.event("DeliveredTimeout");
            }
            return new_round;
        };

        while (true)
        {
            bool completed = false;
            try
            {
                // 3. 先处理取消和 ACK，再驱动重发。无图也走这一步。
                feedback.reset();
                poll();
                link.update();

                // 直行结束后才给 MARK 管线送图。非 Auto 恢复当前目标的单路预览。
                if (mode == serial::Mode::Auto)
                {
                    const auto from = round.stage;
                    app::finish_enter_drive(round, Clock::now(), config);
                    log_transition(log, from, round.stage, "DriveElapsed");
                }
                const bool driving = mode == serial::Mode::Auto && round.stage == Stage::EnterDriveMark;
                const auto target = step_for(round.stage).target;
                pipeline.set_mark_detection(target == Target::Mark);
                pipeline.set_tag_detection(target == Target::Tag);
                const auto frame = cam.read();
                const auto out = driving ? mark::PipelineOutput{}
                    : pipeline.process(frame.work_gray, frame.original_gray,
                                       {frame.frame_id, frame.timestamp_us});

                // 处理后至第二次轮询前读取一次。跨轮时图像和角速度一起丢弃。
                const auto gyro_omega =
                    mode == serial::Mode::Auto && imu ? imu->read() : std::nullopt;
                if (poll())
                    continue;

                // 退出 Auto 已置零，本帧只预览。命令年龄包含本轮 I2C 耗时。
                const auto now = Clock::now();
                const bool first = !previous_us;
                const double dt = previous_us ? (frame.timestamp_us - *previous_us) * 1e-6 : 0.0;
                previous_us = frame.timestamp_us;
                const auto *pose = measured_pose(out, frame, target);
                const auto obs = observation(target, out, pose);
                controller::CurrentState current{};
                bool window = false;
                Stage executed = round.stage;

                // 4. 有效自动帧只 update 一次。两次轮询都没有反馈时，回退命令也要检查过期。
                if (mode == serial::Mode::Auto)
                {
                    const bool expired = now >= valid_until;
                    if (expired)
                    {
                        round.clear_counts();
                        round.follow_history = false;
                        last_sent = {};
                    }
                    app::Input input{};
                    input.now_us = frame.timestamp_us;
                    input.car_velocity = feedback ? controller::Vec2{feedback->vx, feedback->vy}
                                                  : controller::Vec2{last_sent.vx, last_sent.vy};
                    // 同一份角速度供定位、控制器前馈和方位预测。实测零值同样有效。
                    input.car_angular_velocity =
                        gyro_omega.value_or(feedback ? feedback->omega : last_sent.omega);
                    (target == Target::Mark ? input.mark : input.tag) = obs;
                    current.car_velocity = input.car_velocity;
                    current.car_angular_velocity = input.car_angular_velocity;
                    round.odom.update(input.car_velocity, input.car_angular_velocity, dt);
                    if (!driving)
                    {
                        actions.update(input);
                        app::check_timeout(round, actions, now, config);
                        log_transition(log, executed, round.stage,
                                       executed == Stage::ExitLateralTag ? "LateralTimeout" : "Lost");
                    }

                    // 5. 保存当帧阶段，tick 后再看定位和位置。连续确认的转移从下一帧生效。
                    executed = round.stage;
                    const auto &step = step_for(executed);
                    auto command = step.action ? actions.tick(*step.action, target)
                                               : controller::Command{{config.enter_drive_speed_mps, 0}, 0};
                    const auto state = actions.state();
                    current.target_position = actions.target_position(target);
                    current.target_velocity = actions.target_velocity(target);
                    if (state)
                        current.target_heading = state->heading;

                    // Align 本身只转不移。用限幅前的角速度判断，未锚定的零速不算对正。
                    const bool aligned = state && command.angular_velocity == 0.0;
                    const bool measured = pose != nullptr;
                    app::DeliverWindow conditions;
                    app::LogFrame record{};
                    record.before = round.delivery;
                    if (executed == Stage::FollowMark)
                    {
                        conditions = app::in_deliver_window(current, adapter_config, config);
                        window = round.count_window(measured, conditions);
                        record.window_frames = round.window_frames;
                        if (window && round.window_frames >= config.deliver_settle_frames)
                            send_deliver(round, link, log);
                    }

                    // 6. 记录实测侧别，确定扫向。平滑后预测近距并预留退速，再限速和预测方位。
                    const bool follow = step.action == Action::Follow;
                    const bool mark_search = app::is_mark_search(executed);
                    const bool active_recovery = round.active_recovery();
                    auto info = actions.action_info();
                    const auto rfid_leg = round.rfid_leg;
                    std::optional<double> hold_error;
                    const auto keep_heading = [&](double goal)
                    {
                        hold_error = controller::wrap_angle(goal - round.odom.yaw);
                        info.desired.target_heading = 0.0;
                    };
                    const auto moving = [](const controller::Command &value)
                    {
                        return value.velocity.x != 0.0 || value.velocity.y != 0.0 ||
                               value.angular_velocity != 0.0;
                    };
                    const double frame_period = dt > 0.0 && !expired ? dt : 1.0 / 23.0;
                    app::record_side(round, measured, current, config);
                    record.raw = command;
                    if (mark_search)
                    {
                        // 先给本帧重获机会，最后一拍找到也可以直接回 Follow。
                        app::confirm_stage(round, measured, aligned, false, conditions,
                                           current, now, config, adapter_config);
                        command = round.stage == executed ?
                            app::search_mark(round, current.target_heading, now, config, motion_controller)
                            : controller::Command{};
                        if (executed == Stage::LateralSearchMark && round.mark_search)
                            keep_heading(round.mark_search->heading);
                        if (round.stage == Stage::ExitLateralTag)
                        {
                            // 本轮放弃 MARK，取消未确认的投放重发。
                            link.cancel_pending_action();
                            round.delivery = DeliverState::WaitWindow;
                            round.deliverable = false;
                        }
                        record.raw = command;
                    }
                    else if (step.action == Action::SearchRotate)
                        command.angular_velocity = app::scan_omega(
                            round, command.angular_velocity, current.target_heading, now, config);
                    else if (driving || executed == Stage::ExitLateralTag)
                    {
                        keep_heading(round.held_yaw);
                        command.angular_velocity = app::hold_heading(motion_controller,
                                                                     round.odom.yaw, round.held_yaw);
                        record.raw = command;
                    }
                    else if (executed == Stage::ExitAlignTag || executed == Stage::Backup)
                    {
                        if (measured && current.target_position)
                            round.tag_point = round.odom.world_point(*current.target_position);
                        if (executed == Stage::Backup)
                        {
                            keep_heading(round.held_yaw);
                            command = app::rfid_command(round, adapter_config.backup_target_position,
                                                        now, config, motion_controller,
                                                        current, info.desired);
                            record.raw = command;
                        }
                    }

                    record.scan_omega = command.angular_velocity;
                    const bool smooth = follow && current.target_position && moving(command);
                    if (smooth)
                    {
                        const controller::Command previous =
                            round.follow_history
                                ? controller::Command{{last_sent.vx, last_sent.vy}, last_sent.omega}
                                : controller::Command{};
                        command = app::smooth_follow(command, previous, frame_period,
                                                     config.speed_filter_tau_s);
                    }
                    round.follow_history = smooth;
                    const auto projected = app::limit_approach(
                        command, state, current.car_velocity, active_recovery, config);
                    const auto limited = app::limit_velocity(projected, config);
                    const double scale = follow && pose
                        ? app::follow_scale(limited, target, current, frame_period, config)
                        : 1.0;
                    const bool edge_stop = scale == 0.0 && moving(limited.motion);

                    // 连续确认可能切阶段，先留住本拍的搜索范围、计数和投放状态。
                    if (log.recording())
                    {
                        record.id = frame.frame_id;
                        record.stamp_us = frame.timestamp_us;
                        if (!first)
                            record.dt = dt;
                        record.stage = step.name;
                        record.target = target;
                        record.action = step.action;
                        record.measured = measured;
                        record.expired = expired;
                        record.freshness = actions.freshness(target);
                        record.info = info;
                        record.odom_yaw = round.odom.yaw;
                        record.hold_error = hold_error;
                        if (executed == Stage::Backup)
                            record.rfid_leg = rfid_leg;
                        // TAG 对正时仍按接近位置复核，动作本身只控航向。
                        if (executed == Stage::ExitAlignTag)
                            record.info.desired.target_position = adapter_config.approach_target_position;
                        record.state = state;
                        record.current = current;
                        record.gyro = gyro_omega;
                        record.feedback = feedback;
                        if (feedback)
                            record.feedback_age = Seconds(now - feedback_at).count();
                        record.smooth = command;
                        record.projected = projected;
                        record.limited = limited;
                        record.scale = scale;
                        record.active_recovery = active_recovery;
                        record.edge_stop = edge_stop;
                        record.conditions = conditions;
                        record.window = window;
                        record.deliverable = round.deliverable;
                        record.after = round.delivery;
                        record.settled = round.settled;
                        record.zone = !mark_search ? round.zone :
                            executed == Stage::LateralSearchMark ? app::SearchZone::Lateral :
                            app::SearchZone::Half;
                        record.last_side = round.last_side;
                        record.edge_side = round.edge_side;
                        if (record.zone != app::SearchZone::None && executed == round.stage)
                            record.sweep_s = Seconds(now - round.sweep_start.value_or(round.entered)).count();
                    }
                    if (!mark_search)
                        app::confirm_stage(round, measured, aligned, edge_stop, conditions,
                                           current, now, config, adapter_config);
                    command = limited.scaled(scale);
                    last_sent = {command.velocity.x, command.velocity.y, command.angular_velocity};
                    const auto sent_at = Clock::now();
                    valid_until = sent_at + lifetime;
                    if (driving)
                    {
                        // 读帧阻塞时也不能超过直行期限继续发送前进命令。
                        const auto deadline = app::enter_drive_deadline(round, config);
                        if (deadline < valid_until)
                            valid_until = deadline;
                        if (sent_at >= deadline)
                        {
                            command = {};
                            last_sent = {};
                        }
                    }
                    sender.set_velocity(last_sent, valid_until);

                    // 先发布速度，再交付本帧记录。写线程不持有管线缓存。
                    if (log.recording())
                    {
                        record.sent = command;
                        log.frame(std::move(record), sent_at, out, pipeline.last_detection(),
                                  pipeline.last_tag_detection(), pose);
                        const char *reason = "Confirmed";
                        if (mark_search && round.stage != Stage::FollowMark)
                            reason = round.stage == Stage::ExitLateralTag ? "SearchExhausted" :
                                     round.stage == Stage::LateralSearchMark ? "Realigned" : "SweepEnded";
                        else if (!mark_search && round.edge_side != 0)
                            reason = "Edge";
                        else if (executed == Stage::ExitAlignTag && round.stage == Stage::ExitFollowTag)
                            reason = "PositionLost";
                        log_transition(log, executed, round.stage, reason);
                    }
                }

                completed = true;

                // 7. 最后显示。非 Auto 不更新动作库，直接把本帧观测转到车体系。
                if (screen)
                {
                    display::DisplayInput view{};
                    view.frame_size = frame.original_gray.size();
                    view.frame_id = frame.frame_id;
                    view.loop_hz = dt > 0.0 ? 1.0 / dt : 0.0;
                    view.command = {{last_sent.vx, last_sent.vy}, last_sent.omega};
                    if (feedback)
                        view.actual =
                            display::Velocity{{feedback->vx, feedback->vy}, feedback->omega};
                    if (mode == serial::Mode::Auto)
                    {
                        view.mode = step_for(executed).name;
                        if (executed == Stage::FollowMark)
                            view.mode += window ? " WINDOW" : " -";
                    }
                    else
                    {
                        view.mode = mode == serial::Mode::Manual ? "MANUAL " : "FAULT ";
                        view.mode += target == Target::Mark ? "MARK" : "TAG";
                        adapter::AdapterInput preview{};
                        preview.target = target;
                        preview.position_camera = obs.position_camera;
                        preview.velocity_camera = obs.velocity_camera;
                        current = preview_adapter.adapt(preview).current;
                    }
                    show_target(view, pipeline, out, pose, target, current);
                    screen->show(*frame.preview, view);
                }
            }
            catch (const std::exception &)
            {
                // 控制帧失败不刷新命令有效期，发送线程到期归零。仅显示失败保留本帧计数。
                if (!completed)
                    round.clear_counts();
                log.event(completed ? "DisplayFailed" : "FrameFailed");
            }
        }
    }
} // namespace

int main()
{
    // 标准错误仍追加到原文件。逐帧记录单独按轮写 CSV。
    auto *const log = std::freopen("/root/app.log", "a", stderr);
    try
    {
        run();
        return 0;
    }
    catch (const std::exception &error)
    {
        if (log)
            std::fprintf(log, "%s\n", error.what());
        return 1;
    }
}
