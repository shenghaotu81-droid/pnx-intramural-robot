#include "serial/serial.hpp"
#include "serial/codec.hpp"

#include "maix_uart.hpp"
#include "protocol_examples.hpp"
#include "test_support.hpp"

#include <vector>

namespace
{
    using namespace serial;
    using maix::peripheral::uart::UART;

    // 0x0012 确认 seq 为 0 的动作。协议算例 examples::control_ack 确认 seq 为 1 的动作。
    const examples::Bytes ack_zero{
        0xA5, 0x03, 0x00, 0x00, 0x27, 0x12, 0x00, 0x02, 0x00, 0x00, 0xB9, 0x56};

    SerialConfig setup()
    {
        UART::input.clear();
        UART::writes.clear();
        SerialConfig config;
        config.ack_timeout_ms = 0; // 无需等待实时时钟，两次 update 依次触发重发和失败。
        config.max_retries = 1;
        return config;
    }

    void cancel_and_resend()
    {
        Serial link(setup());
        link.cancel_pending_action();
        link.send_action(Action::Deliver);
        link.update();
        link.cancel_pending_action();
        link.cancel_pending_action();
        link.update();
        UART::input = ack_zero;
        test::check(!link.poll(), "取消后不应上报失败或交付迟到的 ACK");

        // 再发同一动作，旧 ACK 不能结束新动作的等待。
        link.send_action(Action::Deliver);
        UART::input = ack_zero;
        test::check(!link.poll(), "旧 ACK 确认了新动作");
        link.update();
        const auto next = encode_action(Action::Deliver, 1);
        const std::vector<examples::Bytes> expected{examples::action, examples::action, next, next};
        test::check(UART::writes == expected, "取消后新动作的序号或重发次数错误");
        UART::input = examples::control_ack;
        const auto result = link.poll();
        link.update();
        test::check(result && std::get<ActionAcked>(*result).action == Action::Deliver &&
                        !link.poll() && UART::writes == expected,
                    "新动作应只确认一次，确认后不再重发或上报失败");
    }

    void cancel_before_retry()
    {
        Serial link(setup());
        link.send_action(Action::Deliver);
        // 一次读入模式、事件和反馈。取消后重复帧仍须回 ACK，只交付一次。
        for (const auto *frame : {&examples::mode, &examples::event, &examples::mode,
                                  &examples::event, &examples::feedback})
            UART::input.insert(UART::input.end(), frame->begin(), frame->end());
        const auto mode = link.poll();
        const auto event = link.poll();
        test::check(mode && std::get<ModeChanged>(*mode).mode == Mode::Auto && event &&
                        std::get<EventReported>(*event).event == Event::Deliverable,
                    "模式或事件未交付");
        link.cancel_pending_action();
        link.update();
        link.update();
        const auto feedback = link.poll();
        test::check(feedback && std::get<VelocityFeedback>(*feedback).vx == 0.5 && !link.poll(),
                    "取消影响了接收缓存、去重或消息交付");
        const std::vector<examples::Bytes> expected{
            examples::action, encode_ack({0x0011, 0}, 1), encode_ack({0x0013, 0}, 2),
            encode_ack({0x0011, 0}, 3), encode_ack({0x0013, 0}, 4)};
        test::check(UART::writes == expected, "取消后不应重发动作或影响自动 ACK");
    }

    void cancel_after_failure()
    {
        Serial link(setup());
        link.send_action(Action::Stop);
        link.update();
        link.update(); // ActionFailed 已入队，等待 poll() 交付。
        link.cancel_pending_action();
        const auto result = link.poll();
        test::check(result && std::get<ActionFailed>(*result).action == Action::Stop && !link.poll(),
                    "取消后应保留已入队的动作失败，且只交付一次");
    }
}

int main()
{
    return test::run({{"重发后取消、迟到 ACK 与下一次投放", cancel_and_resend},
                      {"重发前取消、模式和事件去重与反馈交付", cancel_before_retry},
                      {"取消保留已入队的动作失败", cancel_after_failure}});
}
