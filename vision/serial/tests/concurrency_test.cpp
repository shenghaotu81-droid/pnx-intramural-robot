#include "serial/serial.hpp"
#include "serial/codec.hpp"

#include "maix_uart.hpp"
#include "protocol_examples.hpp"
#include "test_support.hpp"

#include <future>

namespace
{
    using namespace serial;
    using maix::peripheral::uart::UART;

    void concurrent_calls()
    {
        SerialConfig config;
        config.ack_timeout_ms = 0; // 用两次 update 依次触发重发和失败，无需等待实时时钟。
        config.max_retries = 1;
        Serial link(config);
        UART::input = examples::mode;

        constexpr int count = 512;
        const VelocityCommand velocity{0.5, 0.0, 0.3};
        std::promise<void> start;
        auto ready = start.get_future();
        auto sender = std::async(std::launch::async, [&] {
            ready.wait();
            for (int i = 0; i < count; ++i)
                link.send_velocity(velocity);
        });
        start.set_value();
        link.send_action(Action::Deliver);
        const auto mode = link.poll();
        link.update();
        for (int i = 0; i < count; ++i)
            link.send_velocity(velocity);
        link.update();
        const auto result = link.poll();
        sender.get();

        test::check(mode && std::get<ModeChanged>(*mode).mode == Mode::Auto, "模式未交付");
        test::check(result && std::get<ActionFailed>(*result).action == Action::Deliver && !link.poll(),
                    "应只交付一次动作失败");

        uint8_t seq = 0;
        int velocities = 0, actions = 0, acks = 0;
        examples::Bytes original;
        for (const auto &frame : UART::writes)
        {
            if (frame == encode_velocity(velocity, seq))
                ++velocities;
            else if (frame == encode_ack({0x0011, 0}, seq))
                ++acks;
            else if (actions == 0 && frame == encode_action(Action::Deliver, seq))
            {
                original = frame;
                ++actions;
            }
            else
            {
                test::check(actions == 1 && frame == original, "帧内容、顺序或重发序号错误");
                ++actions;
                continue; // 重发沿用原帧，不消耗新序号。
            }
            ++seq;
        }
        test::check(velocities == 2 * count && actions == 2 && acks == 1, "写出帧数错误");
    }
}

int main()
{
    return test::run({{"并发发速、动作重发与自动 ACK", concurrent_calls}});
}
