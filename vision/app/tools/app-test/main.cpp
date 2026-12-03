// 跟踪mark单逻辑测试程序
// app-test：只跟 MARK，全链路验证（相机 → 管线 → 适配 → 控制 → 串口 → 显示），无状态机。
#include <chrono>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <variant>
#include <cstdio>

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
#include "vision/pipeline.hpp"

int main()
{
    // 入口和配置目录
    std::freopen("/root/app_test.log", "w", stderr); // 重定向 stderr 到日志文件
    const std::filesystem::path config_dir("/root/config");

    // 按依赖顺序构造六个对象
    camera::Camera cam(camera::load_camera_config(config_dir / "camera.yaml"));
    mark::Pipeline pipeline(config_dir);
    adapter::Adapter adp(adapter::load_adapter_config(config_dir / "adapter.yaml"));
    controller::Controller ctrl(controller::load_controller_config(config_dir / "controller.yaml"));
    serial::Serial link(serial::load_serial_config(config_dir / "serial.yaml"));
    display::Display screen;

    // 循环外的状态
    serial::Mode mode = serial::Mode::Manual;         // 默认
    serial::VelocityFeedback feedback{};              // 最新一帧 0x0014 车速
    bool has_feedback = false;                        // 标记有没有收到过
    serial::VelocityCommand last_sent{0.0, 0.0, 0.0}; // 上次发出去的目标速度
    int consecutive_failures = 0;                     // 记连续读帧失败
    double loop_hz = 0.0;                             // 算主循环频率
    auto last_tick = std::chrono::steady_clock::now();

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
            std::cerr << "相机读帧失败：" << e.what() << '\n';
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
        input.target = adapter::Target::Mark; // 标固定 Mark，模式固定 Follow
        input.mode = adapter::Mode::Follow;
        input.car_velocity = has_feedback ? controller::Vec2{feedback.vx, feedback.vy} : controller::Vec2{last_sent.vx, last_sent.vy};
        input.car_angular_velocity = has_feedback ? feedback.omega : last_sent.omega;
        bool translation_fresh = false;
        if (!out.tracking.tracks_.empty())
        {
            const auto &track = out.tracking.tracks_.front();
            input.position_camera = track.position_m_;
            input.velocity_camera = track.velocity_mps_;
            // 测试入口以 G4 位置量测年龄限制平移输出。
            const std::chrono::microseconds measurement_age{
                frame.timestamp_us - track.last_measurement_stamp_.received_us_};
            translation_fresh = measurement_age <= std::chrono::milliseconds{500};
        }
        for (const auto &pose : out.poses)
        {
            if (pose.source_ == "MARK" && pose.estimate_)
            {
                input.rvec = pose.estimate_->pose_.rvec_;
                break;
            }
        }

        // 把相机系的目标位置/速度/rvec 转成车体系的 current 和 desired
        const adapter::AdapterOutput adapted = adp.adapt(input);
        // 航向量测时刻使用本帧图像的单调时戳。
        const controller::Command command = ctrl.update(adapted.current, adapted.desired, frame.timestamp_us);

        // Auto 用位置量测年龄限制平移，航向继续使用控制器输出。其他模式发零速。
        const auto linear = translation_fresh ? command.velocity : controller::Vec2{};
        const serial::VelocityCommand sent = mode == serial::Mode::Auto
                                                 ? serial::VelocityCommand{linear.x, linear.y, command.angular_velocity}
                                                 : serial::VelocityCommand{0.0, 0.0, 0.0};
        link.send_velocity(sent);
        last_sent = sent; // 保存本帧实际发送的指令，供下一帧无反馈时使用。

        // 组显示输入
        // 原图尺寸用于把检测坐标映射到屏幕叠加层。
        display::DisplayInput view;
        view.frame_size = frame.original_gray.size();
        view.frame_id = frame.frame_id;
        view.mode = "FOLLOW";
        view.command = display::Velocity{cv::Vec2d(sent.vx, sent.vy), sent.omega};
        view.loop_hz = loop_hz;
        // 检到 MARK 就填目标四边形
        const auto &detection = pipeline.last_detection();
        if (detection.status_ == mark::detector::Status::DETECTED && !detection.detections_.empty())
            view.target_quad = detection.detections_.front().corners_;
        // 有轨迹就填跟踪态（MEASURED/COAST）和目标位置/速度
        if (!out.tracking.tracks_.empty())
        {
            const auto &track = out.tracking.tracks_.front();
            view.track_state = track.state_ == mark::tracking::TrackState::Measured ? "MEASURED" : "COAST";
            if (adapted.current.target_position)
                view.target_position = cv::Vec2d(adapted.current.target_position->x, adapted.current.target_position->y);
            if (adapted.current.target_velocity)
                view.target_velocity = cv::Vec2d(adapted.current.target_velocity->x, adapted.current.target_velocity->y);
        }
        // 收到过反馈才填实测速度 actual
        if (has_feedback)
            view.actual = display::Velocity{cv::Vec2d(feedback.vx, feedback.vy), feedback.omega};
        // 推屏
        screen.show(*frame.preview, view);
    }
}
