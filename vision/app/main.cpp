// 正式主程序：进场找 MARK、跟随投放、对正后找 TAG、后退扫 RFID。
#include "actions_config_loader.hpp"
#include "adapter/adapter.hpp"
#include "adapter/config_loader.hpp"
#include "app_config_loader.hpp"
#include "camera/camera.hpp"
#include "camera/config_loader.hpp"
#include "controller/config_loader.hpp"
#include "deliver_window.hpp"
#include "display/display.hpp"
#include "limits.hpp"
#include "serial/config_loader.hpp"
#include "serial/serial.hpp"
#include "speed_sender.hpp"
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
#include <variant>

namespace
{
    // 本轮 Auto 的阶段。ExitAlignMark 起属于退出段，顺序与 step_for 的表一致。
    enum class Stage
    {
        EnterSearchMark, // 进场旋转找 MARK
        FollowMark,      // 跟随 MARK，判断投放窗口
        SearchMark,      // MARK 丢检超时，旋转重找
        ExitAlignMark,   // 投放完成，原地对正 MARK
        ExitLateralTag,  // 向右平移找 TAG
        ExitSearchTag,   // 原地旋转找 TAG
        ExitFollowTag,   // 跟随 TAG 到退出位置
        ExitAlignTag,    // 对正 TAG 并确认位置
        Backup           // 后退扫 RFID，等电控切出 Auto
    };

    // 投放等待独立于 MARK 的跟随和搜索，切换动作时保留。
    enum class DeliverState
    {
        WaitWindow,   // 等投放窗口连续满足
        WaitAck,      // 已发投放，等动作确认
        WaitDelivered // 已确认，等投放完成事件
    };

    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::duration<double>;
    using adapter::Target;
    using app::Action;

    // 阶段、动作与屏显名一一对应。切阶段时重新取本帧要执行的动作。
    struct Step
    {
        Target target;
        Action action;
        const char *name;
    };

    const Step &step_for(Stage stage)
    {
        // 顺序与 Stage 一致。进场搜索和丢检后的搜索共用动作，计时各自从头开始。
        static constexpr Step steps[] = {
            {Target::Mark, Action::SearchRotate, "ENTER_SEARCH_MARK"},
            {Target::Mark, Action::Follow, "FOLLOW_MARK"},
            {Target::Mark, Action::SearchRotate, "SEARCH_MARK"},
            {Target::Mark, Action::Align, "EXIT_ALIGN_MARK"},
            {Target::Tag, Action::SearchLateral, "EXIT_LATERAL_TAG"},
            {Target::Tag, Action::SearchRotate, "EXIT_SEARCH_TAG"},
            {Target::Tag, Action::Follow, "EXIT_FOLLOW_TAG"},
            {Target::Tag, Action::Align, "EXIT_ALIGN_TAG"},
            {Target::Tag, Action::Backup, "BACKUP"},
        };
        return steps[static_cast<std::size_t>(stage)];
    }

    // 一轮 Auto 的流程状态。投放等待跨 MARK 跟随和搜索保留。
    struct Round
    {
        Stage stage = Stage::EnterSearchMark;
        Clock::time_point entered;                    // 阶段开始时刻
        std::optional<Clock::time_point> sweep_start; // 锚定后开始角度界扫
        int settled = 0;                              // 找到、到位或对正的连续帧数

        bool deliverable = false;
        DeliverState delivery = DeliverState::WaitWindow;
        Clock::time_point ack_at; // 收到投放 ACK 后才开始等 Delivered
        int window_frames = 0;

        void clear_counts()
        {
            settled = 0;
            window_frames = 0;
        }

        void enter(Stage next, Clock::time_point now)
        {
            stage = next;
            entered = now;
            sweep_start.reset();
            clear_counts();
        }
    };

    // 投放消息。切出 Auto 由主循环处理，退出段不再接受投放状态转移。
    void handle_delivery(Round &round, serial::Serial &link, const serial::Message &message)
    {
        if (round.stage >= Stage::ExitAlignMark)
            return;

        if (const auto *event = std::get_if<serial::EventReported>(&message))
        {
            round.deliverable = event->event == serial::Event::Deliverable;
            if (round.deliverable)
                return;

            // CannotDeliver 终止等待。Delivered 早于 ACK 或晚于超时都直接进入退出段。
            link.cancel_pending_action();
            round.delivery = DeliverState::WaitWindow;
            round.window_frames = 0;
            if (event->event == serial::Event::Delivered)
                round.enter(Stage::ExitAlignMark, Clock::now());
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

    // 动作选择。丢检和横移超时当帧生效，不等下一次 tick。
    void check_timeout(Round &round, const app::StateMachine &actions, Clock::time_point now,
                       const app::AppConfig &config)
    {
        if (round.stage == Stage::FollowMark &&
            actions.freshness(Target::Mark) >= config.mark_freshness_timeout_s)
            round.enter(Stage::SearchMark, now);
        else if (round.stage == Stage::ExitLateralTag &&
                 now - round.entered >= Seconds(config.exit_search_timeout_s))
            round.enter(Stage::ExitSearchTag, now);
        else if ((round.stage == Stage::ExitFollowTag || round.stage == Stage::ExitAlignTag) &&
                 actions.freshness(Target::Tag) > config.tag_freshness_timeout_s)
            round.enter(Stage::ExitSearchTag, now);
    }

    // 未锚定先转 T 秒，之后每 2T 秒换向。锚定后沿用动作库左右界，超时才整圈扫。
    double scan_omega(Round &round, double omega, bool anchored, Clock::time_point now,
                      const app::AppConfig &config)
    {
        if (!anchored)
        {
            const double t = config.scan_flip_interval_s;
            const double elapsed = Seconds(now - round.entered).count();
            if (t > 0.0 && std::fmod(elapsed + t, 4.0 * t) >= 2.0 * t)
                return -omega;
            return omega;
        }
        if (!round.sweep_start)
            round.sweep_start = now;
        if (now - *round.sweep_start >= Seconds(config.search_rotate_timeout_s))
            return config.full_circle_scan_angular_velocity_radps;
        return omega;
    }

    // tick 后确认到位。只改下一帧的阶段，本帧仍下发和显示刚才执行的动作。
    void confirm_stage(Round &round, bool measured, bool aligned,
                       const std::optional<controller::Vec2> &position, Clock::time_point now,
                       const app::AppConfig &config, const adapter::AdapterConfig &adapter)
    {
        const auto confirm = [&](bool reached, Stage next)
        {
            round.settled = reached ? round.settled + 1 : 0;
            if (reached && round.settled >= config.settle_frames)
                round.enter(next, now);
        };

        switch (round.stage)
        {
        case Stage::EnterSearchMark:
        case Stage::SearchMark:
            confirm(measured, Stage::FollowMark);
            break;
        case Stage::ExitAlignMark:
            confirm(aligned, Stage::ExitLateralTag);
            break;
        case Stage::ExitLateralTag:
        case Stage::ExitSearchTag:
            confirm(measured, Stage::ExitFollowTag);
            break;
        case Stage::ExitFollowTag:
        case Stage::ExitAlignTag:
        {
            // 原地转动也会改变车体系位置。对正时缺测清计数，实测超差才回跟随。
            const auto &goal = adapter.approach_target_position;
            const bool in_place =
                position &&
                std::abs(position->x - goal.x) <= config.exit_tolerance_x_m &&
                std::abs(position->y - goal.y) <= config.exit_tolerance_y_m;
            if (round.stage == Stage::ExitFollowTag)
                confirm(in_place, Stage::ExitAlignTag);
            else if (measured && !in_place)
                round.enter(Stage::ExitFollowTag, now);
            else
                confirm(in_place && aligned, Stage::Backup);
            break;
        }
        case Stage::FollowMark:
        case Stage::Backup:
            break;
        }
    }

    // 投放满帧时当帧发一次。失败和超时都从零重新计数，等 ACK 期间由串口库重发。
    bool check_window(Round &round, serial::Serial &link, bool measured,
                      const controller::CurrentState &current,
                      const app::AppConfig &config, const adapter::AdapterConfig &adapter)
    {
        bool window = false;
        if (measured && round.delivery == DeliverState::WaitWindow && current.target_position &&
            current.target_heading)
        {
            const auto &p = *current.target_position;
            const auto &goal = adapter.follow_target_position;
            window = app::in_deliver_window({p.x - goal.x, p.y - goal.y},
                                            *current.target_heading - adapter.follow_target_heading,
                                            current.target_velocity, round.deliverable, config);
        }
        round.window_frames = window ? round.window_frames + 1 : 0;
        if (window && round.window_frames >= config.deliver_settle_frames)
        {
            round.window_frames = 0;
            try
            {
                link.send_action(serial::Action::Deliver);
                round.delivery = DeliverState::WaitAck;
            }
            catch (const std::runtime_error &)
            {
                // 首发失败不进入等待，本帧照常下发跟随速度，下一帧重新数窗口。
            }
        }
        return window;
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
        app::StateMachine actions(app::load_actions_config(dir / "actions.yaml"), adapter_config,
                                  controller::load_controller_config(dir / "controller.yaml"));
        camera::Camera cam(camera::load_camera_config(dir / "camera.yaml"));
        mark::Pipeline pipeline(dir);
        std::optional<display::Display> screen;
        if (config.display_enabled)
            screen.emplace();

        serial::Serial link(serial::load_serial_config(dir / "serial.yaml"));
        app::SpeedSender sender([&](const serial::VelocityCommand &v) { link.send_velocity(v); });
        sender.start();

        serial::Mode mode = serial::Mode::Manual;
        Round round;
        serial::VelocityCommand last_sent{};
        Clock::time_point valid_until{};
        const auto lifetime = std::chrono::duration_cast<Clock::duration>(
            Seconds(config.camera_failure_timeout_s));
        std::optional<std::int64_t> previous_us;

        // 2. 读帧前和处理后各排空一次串口。同批消息按到达顺序处理，保留换轮后的事件。
        std::optional<serial::VelocityFeedback> feedback;
        const auto poll = [&]()
        {
            bool new_round = false;
            while (const auto message = link.poll())
            {
                if (const auto *change = std::get_if<serial::ModeChanged>(&*message))
                {
                    if (change->mode == mode)
                        continue;
                    mode = change->mode;
                    last_sent = {};
                    sender.set_velocity({});
                    if (mode != serial::Mode::Auto)
                    {
                        link.cancel_pending_action();
                        continue;
                    }

                    // 仅非 Auto → Auto 复位。换检测目标时保留动作库的航向与定位。
                    new_round = true;
                    pipeline.reset();
                    actions.reset();
                    round = {};
                    round.entered = Clock::now();
                    previous_us.reset();
                    feedback.reset();
                }
                else if (const auto *v = std::get_if<serial::VelocityFeedback>(&*message))
                    feedback = *v;
                else if (mode == serial::Mode::Auto)
                    handle_delivery(round, link, *message);
            }
            if (mode == serial::Mode::Auto && round.delivery == DeliverState::WaitDelivered &&
                Clock::now() - round.ack_at >= Seconds(config.delivered_timeout_s))
                round.delivery = DeliverState::WaitWindow;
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

                // 所有模式按当前阶段只跑一路。Manual / Fault 的观测只供预览。
                const auto target = step_for(round.stage).target;
                pipeline.set_mark_detection(target == Target::Mark);
                pipeline.set_tag_detection(target == Target::Tag);
                const auto frame = cam.read();
                const auto out = pipeline.process(frame.work_gray, frame.original_gray,
                                                  {frame.frame_id, frame.timestamp_us});

                // 画面处理期间若跨轮，丢掉旧图。退出 Auto 已置零，本帧只预览。
                if (poll())
                    continue;

                const auto now = Clock::now();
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
                    if (now >= valid_until)
                    {
                        round.clear_counts();
                        last_sent = {};
                    }
                    app::Input input{};
                    input.now_us = frame.timestamp_us;
                    input.car_velocity = feedback ? controller::Vec2{feedback->vx, feedback->vy}
                                                  : controller::Vec2{last_sent.vx, last_sent.vy};
                    input.car_angular_velocity = feedback ? feedback->omega : last_sent.omega;
                    (target == Target::Mark ? input.mark : input.tag) = obs;
                    current.car_velocity = input.car_velocity;
                    current.car_angular_velocity = input.car_angular_velocity;
                    actions.update(input);
                    check_timeout(round, actions, now, config);

                    // 5. 保存当帧阶段，tick 后再看定位和位置。连续确认的转移从下一帧生效。
                    executed = round.stage;
                    const auto &step = step_for(executed);
                    auto command = actions.tick(step.action, target);
                    const auto state = actions.state();
                    current.target_position = actions.target_position(target);
                    current.target_velocity = actions.target_velocity(target);
                    if (state)
                        current.target_heading = state->heading;

                    // Align 本身只转不移。用限幅前的角速度判断，未锚定的零速不算对正。
                    const bool aligned = state && command.angular_velocity == 0.0;
                    if (executed == Stage::FollowMark)
                        window = check_window(round, link, pose != nullptr, current, config,
                                              adapter_config);

                    // 6. 仅实测 Follow 限制转动，所有动作分轴限速。新命令和截止时刻一起发布。
                    if (step.action == Action::SearchRotate)
                        command.angular_velocity = scan_omega(
                            round, command.angular_velocity, state.has_value(), now, config);
                    else if (step.action == Action::Follow && pose)
                        command.angular_velocity = app::limit_follow_omega(
                            command.angular_velocity, target, current, dt, config);

                    confirm_stage(round, pose != nullptr, aligned, current.target_position, now,
                                  config, adapter_config);
                    const auto v = app::limit_velocity(command.velocity, config);
                    last_sent = {v.x, v.y, command.angular_velocity};
                    valid_until = Clock::now() + lifetime;
                    sender.set_velocity(last_sent, valid_until);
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
            }
        }
    }
} // namespace

int main()
{
    // 启动失败只记一次原因。运行时不逐帧写日志。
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
