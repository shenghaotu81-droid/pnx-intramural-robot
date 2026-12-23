// MARK / TAG 跟随测试：相机 → 管线 → 适配 → 控制 → 串口 → 显示。
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <variant>

#include <opencv2/core.hpp>

#include "adapter/adapter.hpp"
#include "adapter/config_loader.hpp"
#include "camera/camera.hpp"
#include "camera/config_loader.hpp"
#include "controller/config_loader.hpp"
#include "controller/controller.hpp"
#include "display/display.hpp"
#include "serial/config_loader.hpp"
#include "serial/serial.hpp"
#include "speed_sender.hpp"
#include "vision/pipeline.hpp"
#include "config_loader.hpp"

int main()
{
    // 每次启动在原日志末尾分段。START 记 Unix 秒和本次控制器实际加载的参数。
    auto *const log = std::freopen("/root/app_test.log", "a", stderr);
    const auto start_time = std::time(nullptr);
    const std::filesystem::path config_dir("/root/config");
    const auto controller_config = controller::load_controller_config(config_dir / "controller.yaml");
    const auto &position = controller_config.position;
    if (log)
        std::fprintf(log, "START,%lld,gain_x=%.15g,gain_y=%.15g,ff_x=%.15g,ff_y=%.15g,"
                          "heading_gain=%.15g,yaw_alpha=%.15g\n",
                     static_cast<long long>(start_time), position.gain_x, position.gain_y,
                     position.feedforward_gain_x, position.feedforward_gain_y,
                     controller_config.heading.gain, controller_config.yaw_filter.alpha);

    // 按依赖顺序构造七个对象
    camera::Camera cam(camera::load_camera_config(config_dir / "camera.yaml"));
    mark::Pipeline pipeline(config_dir);
    adapter::Adapter adp(adapter::load_adapter_config(config_dir / "adapter.yaml"));
    controller::Controller ctrl(controller_config);
    serial::Serial link(serial::load_serial_config(config_dir / "serial.yaml"));
    app::SpeedSender sender(
        [&link](const serial::VelocityCommand &command)
        {
            link.send_velocity(command);
        });
    sender.start();
    display::Display screen;

    // 读取 app-test.yaml 配置，设置管线的 MARK / TAG 开关
    app_test::App_testConfig app_test_config = app_test::load_app_test_config(config_dir / "app-test.yaml");
    pipeline.set_mark_detection(app_test_config.mark_enabled_);
    pipeline.set_tag_detection(app_test_config.tag_enabled_);

    // 循环外的状态
    serial::Mode mode = serial::Mode::Manual;         // 默认
    serial::VelocityFeedback feedback{};              // 最新一帧 0x0014 车速
    bool has_feedback = false;                        // 标记本帧有没有收到反馈
    serial::VelocityCommand last_sent{0.0, 0.0, 0.0}; // 上帧交给发送线程的目标速度
    int consecutive_failures = 0;                     // 记连续读帧失败
    double loop_hz = 0.0;                             // 算主循环频率
    auto last_tick = std::chrono::steady_clock::now();
    cv::Vec3d last_tag_position{};                // 上次跟随的 TAG 位置（相机系）
    std::optional<std::int64_t> last_tag_stamp_us; // 有位姿后才记时戳

    while (true)
    {
        // 读帧
        camera::Frame frame{};
        try
        {
            frame = cam.read();
        }
        catch (const std::runtime_error &e)
        {
            if (log)
                std::cerr << "相机读帧失败：" << e.what() << '\n';
            sender.set_velocity({0.0, 0.0, 0.0});
            last_sent = {0.0, 0.0, 0.0};
            if (++consecutive_failures >= 30)
                return 1;
            continue;
        }
        consecutive_failures = 0;

        // 帧间隔计时
        const auto now = std::chrono::steady_clock::now();
        const double dt = std::chrono::duration<double>(now - last_tick).count();
        last_tick = now;
        if (dt > 0.0)
            loop_hz = loop_hz == 0.0 ? 1.0 / dt : 0.9 * loop_hz + 0.1 / dt; // 滑动平均（EMA）；alpha = 0.1 平滑

        // pipeline 处理：输入同帧双灰度图、帧号和时间戳，输出跟踪结果和位姿观测。
        const mark::PipelineOutput out = pipeline.process(frame.work_gray, frame.original_gray,
                                                          {frame.frame_id, frame.timestamp_us});
        has_feedback = false; // 本帧先清零，收到反馈再置 true

        // 收串口：把 poll() 队列排空
        // 收到 ModeChanged 就更新 mode；收到 VelocityFeedback 就更新 feedback，并把 has_feedback 置 true（其他暂不处理）
        while (std::optional<serial::Message> msg = link.poll())
        {
            if (const auto *m = std::get_if<serial::ModeChanged>(&*msg))
                mode = m->mode;
            else if (const auto *f = std::get_if<serial::VelocityFeedback>(&*msg))
            {
                feedback = *f;
                has_feedback = true;
            }
        }

        // 重发定时器
        link.update();

        // 组 adapter 输入
        adapter::AdapterInput input;
        input.target = adapter::Target::Mark; // 默认 Mark
        input.mode = adapter::Mode::Follow;
        input.car_velocity = has_feedback ? controller::Vec2{feedback.vx, feedback.vy} : controller::Vec2{last_sent.vx, last_sent.vy};
        input.car_angular_velocity = has_feedback ? feedback.omega : last_sent.omega;
        const auto position_is_fresh = [stamp_us = frame.timestamp_us](std::int64_t measurement_us)
        {
            return std::chrono::microseconds{stamp_us - measurement_us} <= std::chrono::milliseconds{500};
        };
        const auto &tracks = out.tracking.tracks_;
        const auto *track = tracks.empty() ? nullptr : &tracks.front();
        const bool mark_fresh = track && position_is_fresh(track->last_measurement_stamp_.received_us_);
        const mark::pose::PoseObservation *tag_pose = nullptr;

        // MARK 的 COAST 轨迹在超时后仍会发布。按最后量测年龄决定是否让 TAG 接管。
        if (!mark_fresh)
        {
            for (const auto &pose : out.poses)
            {
                if (pose.source_ == "APRILTAG" && pose.estimate_)
                {
                    tag_pose = &pose;
                    input.rvec = pose.estimate_->pose_.rvec_;
                    last_tag_position = pose.estimate_->pose_.t_m_;
                    last_tag_stamp_us = pose.stamp_.received_us_;
                    break;
                }
            }
            // 丢失后只短暂保留位置，以最后一次 TAG 位姿的时戳为准。
            if (last_tag_stamp_us && position_is_fresh(*last_tag_stamp_us))
            {
                input.target = adapter::Target::Tag;
                input.position_camera = last_tag_position;
            }
        }

        if (input.target == adapter::Target::Mark)
        {
            if (track)
            {
                input.position_camera = track->position_m_;
                input.velocity_camera = track->velocity_mps_;
            }
            for (const auto &pose : out.poses)
            {
                if (pose.source_ == "MARK" && pose.estimate_)
                {
                    input.rvec = pose.estimate_->pose_.rvec_;
                    break;
                }
            }
        }

        // 把相机系的目标位置/速度/rvec 转成车体系的 current 和 desired
        const adapter::AdapterOutput adapted = adp.adapt(input);
        // 航向量测时刻使用本帧图像的单调时戳。
        const controller::Command command = ctrl.update(adapted.current, adapted.desired, frame.timestamp_us);

        // Auto 仅在 MARK 量测或 TAG 缓存有效时发送平移，航向继续使用控制器输出。
        const bool translation_fresh = mark_fresh || input.target == adapter::Target::Tag;
        const auto linear = translation_fresh ? command.velocity : controller::Vec2{};
        const serial::VelocityCommand sent = mode == serial::Mode::Auto
                                                 ? serial::VelocityCommand{linear.x, linear.y, command.angular_velocity}
                                                 : serial::VelocityCommand{0.0, 0.0, 0.0};
        sender.set_velocity(sent);
        // DATA 记交给发送线程时的单调微秒、最终指令、本轮最新反馈和串口模式。
        const auto sent_at = std::chrono::steady_clock::now().time_since_epoch();
        const auto sent_us = std::chrono::duration_cast<std::chrono::microseconds>(sent_at).count();
        last_sent = sent; // 仅供下一帧无反馈时回退，日志中缺测写 nan。
        constexpr double missing = std::numeric_limits<double>::quiet_NaN();
        if (log)
            std::fprintf(log, "DATA,%lld,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%d\n",
                         static_cast<long long>(sent_us), sent.vx, sent.vy, sent.omega,
                         has_feedback ? feedback.vx : missing, has_feedback ? feedback.vy : missing,
                         has_feedback ? feedback.omega : missing, static_cast<int>(mode));

        // 组显示输入
        // 原图尺寸用于把检测坐标映射到屏幕叠加层。
        display::DisplayInput view;
        view.frame_size = frame.original_gray.size();
        view.frame_id = frame.frame_id;
        view.mode = "FOLLOW";
        view.command = display::Velocity{cv::Vec2d(sent.vx, sent.vy), sent.omega};
        view.loop_hz = loop_hz;
        if (input.target == adapter::Target::Mark)
        {
            const auto &detection = pipeline.last_detection();
            if (detection.status_ == mark::detector::Status::DETECTED && !detection.detections_.empty())
                view.target_quad = detection.detections_.front().corners_;
            if (track)
                view.track_state = track->state_ == mark::tracking::TrackState::Measured ? "MEASURED" : "COAST";
        }
        else if (tag_pose)
        {
            // 用本次位姿对应的检测画框。仅保留 TAG 位置时没有框。
            const auto &tag_corners = pipeline.last_tag_detection()[tag_pose->detection_index_].corners_;
            std::array<cv::Point2f, 4> quad;
            for (std::size_t i = 0; i < quad.size(); ++i)
                quad[i] = cv::Point2f(tag_corners[i]);
            view.target_quad = quad;
        }
        // 目标位置/速度跟当前目标走（MARK 或 TAG），不依赖跟踪器。
        if (adapted.current.target_position)
            view.target_position = cv::Vec2d(adapted.current.target_position->x, adapted.current.target_position->y);
        if (adapted.current.target_velocity)
            view.target_velocity = cv::Vec2d(adapted.current.target_velocity->x, adapted.current.target_velocity->y);
        // 本帧收到反馈才填实测速度 actual
        if (has_feedback)
            view.actual = display::Velocity{cv::Vec2d(feedback.vx, feedback.vy), feedback.omega};
        // 推屏
        screen.show(*frame.preview, view);
    }
}
