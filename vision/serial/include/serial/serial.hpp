// Serial 类：send_velocity、send_action、poll、update
// Serial 类声明
// Serial
#pragma once

#include <memory>
#include <optional>

#include "serial/config.hpp"
#include "serial/types.hpp"

namespace serial
{

    class Serial
    {
      public:
        // 构造：先把 A18、A19 的引脚功能切到 UART1_RX、UART1_TX（pinmap），再打开串口设备。
        // 打开失败抛 std::runtime_error。
        explicit Serial(const SerialConfig &config);
        // 析构函数，声明在头文件、定义在 .cpp；pimpl 的原因：析构时要 delete Impl，必须在 Impl 完整定义的地方
        ~Serial();
        // 禁止拷贝构造和拷贝赋值。Serial 独占一个 Impl，不能复制，也顺带禁了移动（不会自动生成）
        Serial(const Serial &) = delete;
        Serial &operator=(const Serial &) = delete;

        // 发 0x0001 速度指令，无 ACK。调用方保证发送频率不低于 20 Hz。
        void send_velocity(const VelocityCommand &command);

        // 发 0x0002 动作指令，启动可靠发送（等 ACK，重发由 update() 驱动）。
        void send_action(Action action);

        // 轮询一条消息。串口无待收字节时直接处理缓存，无消息返回 std::nullopt。
        // 收到 0x0011 / 0x0013 时自动回 0x0003 ACK。
        std::optional<Message> poll();

        // 每主循环调用一次，驱动 0x0002 的重发定时器（默认 50 ms 超时，最多重发 3 次，可配）。
        void update();

      private:
        // Impl 独占 MaixCDK UART 和收发状态，SDK 类型仅出现在实现文件里。
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };

} // namespace serial
