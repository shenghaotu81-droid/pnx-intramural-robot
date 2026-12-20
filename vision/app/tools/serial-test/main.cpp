// 串口测试工具：与控制板联调协议 v0.5 的全部消息。
//
// 用法（SSH 登录板子后运行，Ctrl+C 退出）：
//   serial_test                          只监听：打印收到的模式、事件和速度反馈汇总
//   serial_test velocity <vx> <vy> <omega> [秒]
//                                        定拍发送速度指令，默认持续到 Ctrl+C
//   serial_test action deliver|stop     发送一次动作指令，等 ACK 确认
//
// 收到消息的确认方式：poll() 返回一条就打印一条，带时间戳。
// 速度反馈 30 Hz 不逐条打印，每秒汇总一次条数和最新值，避免刷屏。
// 发送函数不抛异常只说明帧写进了串口，对方是否收到看回来的消息：
// 动作的 ActionAcked 是收到确认，ActionFailed 是重发耗尽仍无 ACK。

#include "serial/serial.hpp"
#include "speed_sender.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>
#include <thread>
#include <variant>

#include <unistd.h>

namespace
{

    // Ctrl+C 只置标志，主循环自己退出并做清理，不在信号处理里做事。
    std::atomic<bool> g_stop{false};

    void on_signal(int)
    {
        g_stop.store(true);
    }

    // 程序启动时刻，打印的时间戳是相对它的秒数，现场对时序够用。
    const auto g_start = std::chrono::steady_clock::now();

    double elapsed_s()
    {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - g_start).count();
    }

    // 枚举转字符串
    const char *mode_name(serial::Mode mode)
    {
        switch (mode)
        {
        case serial::Mode::Manual:
            return "Manual";
        case serial::Mode::Auto:
            return "Auto";
        case serial::Mode::Fault:
            return "Fault";
        }
        return "?";
    }

    const char *event_name(serial::Event event)
    {
        switch (event)
        {
        case serial::Event::Deliverable:
            return "Deliverable";
        case serial::Event::CannotDeliver:
            return "CannotDeliver";
        case serial::Event::Delivered:
            return "Delivered";
        }
        return "?";
    }

    const char *action_name(serial::Action action)
    {
        switch (action)
        {
        case serial::Action::Deliver:
            return "Deliver";
        case serial::Action::Stop:
            return "Stop";
        }
        return "?";
    }

    // 速度反馈的每秒汇总状态：这一秒收了多少条，最新一条的值。
    struct FeedbackSummary
    {
        int count = 0;
        serial::VelocityFeedback latest{0.0, 0.0, 0.0};
        double window_start_s = 0.0;
    };

    // 处理一条收到的消息：低频消息逐条打印，速度反馈只计数汇总。
    void handle_message(const serial::Message &message, FeedbackSummary &feedback)
    {
        std::visit(
            [&feedback](const auto &msg) {
                using T = std::decay_t<decltype(msg)>;
                if constexpr (std::is_same_v<T, serial::ModeChanged>)
                {
                    std::printf("[%8.3f] mode    %s\n", elapsed_s(), mode_name(msg.mode));
                }
                else if constexpr (std::is_same_v<T, serial::EventReported>)
                {
                    std::printf("[%8.3f] event   %s\n", elapsed_s(), event_name(msg.event));
                }
                else if constexpr (std::is_same_v<T, serial::VelocityFeedback>)
                {
                    feedback.count += 1;
                    feedback.latest = msg;
                }
                else if constexpr (std::is_same_v<T, serial::ActionAcked>)
                {
                    std::printf("[%8.3f] ack     %s 已确认\n", elapsed_s(),
                                action_name(msg.action));
                }
                else if constexpr (std::is_same_v<T, serial::ActionFailed>)
                {
                    std::printf("[%8.3f] ack     %s 失败，重发耗尽无 ACK\n", elapsed_s(),
                                action_name(msg.action));
                }
            },
            message);
        std::fflush(stdout);
    }

    // 满一秒就打印速度反馈汇总并清零计数。没收到也打印，条数 0 本身就是信息。
    void maybe_print_feedback(FeedbackSummary &feedback)
    {
        const double now_s = elapsed_s();
        if (now_s - feedback.window_start_s < 1.0)
        {
            return;
        }
        std::printf("[%8.3f] feedback %d 条/s，最新 vx=%.3f vy=%.3f omega=%.3f\n", now_s,
                    feedback.count, feedback.latest.vx, feedback.latest.vy,
                    feedback.latest.omega);
        std::fflush(stdout);
        feedback.count = 0;
        feedback.window_start_s = now_s;
    }

    void print_usage(const char *program)
    {
        std::printf("用法:\n");
        std::printf("  %s                          只监听\n", program);
        std::printf("  %s velocity <vx> <vy> <omega> [秒]\n", program);
        std::printf("  %s action deliver|stop\n", program);
    }

} // namespace

int main(int argc, char *argv[])
{
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    // 点图标启动没有终端，打印重定向到日志文件；SSH 运行时不重定向。
    const bool icon_launch = !isatty(STDOUT_FILENO) && !isatty(STDIN_FILENO);
    if (icon_launch)
    {
        std::freopen("/root/serial-test.log", "w", stdout);
        std::freopen("/root/serial-test.log", "a", stderr);
        std::setvbuf(stdout, nullptr, _IOLBF, 0);
        std::printf("argc=%d", argc);
        for (int i = 1; i < argc; ++i)
        {
            std::printf(" argv[%d]=%s", i, argv[i]);
        }
        std::printf("\n");
    }

    // 解析参数，决定这次测什么。无参数是只监听，点图标启动也安全。
    enum class TestMode
    {
        Listen,
        Velocity,
        Action,
    };
    TestMode mode = TestMode::Listen;
    serial::VelocityCommand velocity{0.0, 0.0, 0.0};
    double duration_s = 0.0; // 0 表示一直跑到 Ctrl+C（Velocity 模式用）
    serial::Action action = serial::Action::Deliver;

    if (argc >= 2 && std::strcmp(argv[1], "velocity") == 0)
    {
        if (argc < 5)
        {
            print_usage(argv[0]);
            return 1;
        }
        mode = TestMode::Velocity;
        velocity.vx = std::atof(argv[2]);
        velocity.vy = std::atof(argv[3]);
        velocity.omega = std::atof(argv[4]);
        if (argc >= 6)
        {
            duration_s = std::atof(argv[5]);
        }
    }
    else if (argc >= 2 && std::strcmp(argv[1], "action") == 0)
    {
        if (argc < 3 ||
            (std::strcmp(argv[2], "deliver") != 0 && std::strcmp(argv[2], "stop") != 0))
        {
            print_usage(argv[0]);
            return 1;
        }
        mode = TestMode::Action;
        action = std::strcmp(argv[2], "deliver") == 0 ? serial::Action::Deliver
                                                       : serial::Action::Stop;
    }
    else if (argc >= 2 && !icon_launch)
    {
        print_usage(argv[0]);
        return 1;
    }

    try
    {
        // 默认配置：/dev/ttyS1、115200、ACK 超时 50 ms、动作最多重发 3 次。
        // 要改直接给字段赋值，例如 config.max_retries = 5。
        serial::SerialConfig config;
        serial::Serial serial(config);
        std::printf("[%8.3f] 串口已打开 %s %d\n", elapsed_s(), config.device.c_str(),
                    config.baudrate);

        // 速度发送线程：注入 serial 的发送函数，33 ms 定拍发最新速度。
        // 声明在 serial 之后，析构顺序相反，线程先停、串口后关。
        app::SpeedSender sender(
            [&serial](const serial::VelocityCommand &command) {
                serial.send_velocity(command);
            });

        if (mode == TestMode::Velocity)
        {
            sender.set_velocity(velocity);
            sender.start();
            std::printf("[%8.3f] 发送速度 vx=%.3f vy=%.3f omega=%.3f\n", elapsed_s(),
                        velocity.vx, velocity.vy, velocity.omega);
        }
        else if (mode == TestMode::Action)
        {
            // 动作只发一次，可靠发送在库内：等 ACK，超时重发由 update() 驱动。
            serial.send_action(action);
            std::printf("[%8.3f] 发送动作 %s，等 ACK\n", elapsed_s(), action_name(action));
        }
        else
        {
            std::printf("[%8.3f] 只监听，不发送\n", elapsed_s());
        }
        std::fflush(stdout);

        // 主循环：先 poll 把已到的消息取完，再 update 驱动动作重发。
        // 每轮睡 5 ms，避免空转占满 CPU；poll 本身不阻塞。
        FeedbackSummary feedback;
        feedback.window_start_s = elapsed_s();
        while (!g_stop.load())
        {
            while (auto message = serial.poll())
            {
                handle_message(*message, feedback);
            }
            serial.update();
            maybe_print_feedback(feedback);

            if (duration_s > 0.0 && elapsed_s() >= duration_s)
            {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }

        // 退出清理：先发零速再停线程，车不会带着最后的速度指令走。
        if (mode == TestMode::Velocity)
        {
            sender.set_velocity({0.0, 0.0, 0.0});
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            sender.stop();
            std::printf("[%8.3f] 已发零速并停止发送\n", elapsed_s());
        }
    }
    catch (const std::exception &e)
    {
        std::printf("[%8.3f] 异常: %s\n", elapsed_s(), e.what());
        return 1;
    }

    std::printf("[%8.3f] 退出\n", elapsed_s());
    return 0;
}
