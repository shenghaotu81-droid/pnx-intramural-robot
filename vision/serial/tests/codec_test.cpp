#include "serial/codec.hpp"

#include "protocol_examples.hpp"
#include "test_support.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace
{
    using examples::Bytes;
    using namespace serial;

    std::string hex(const Bytes &bytes)
    {
        std::ostringstream output;
        for (uint8_t byte : bytes)
            output << ' ' << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
                   << static_cast<unsigned>(byte);
        return output.str();
    }

    void check_encoded(const Bytes &actual, const Bytes &expected, const std::string &label)
    {
        if (actual != expected)
            throw std::runtime_error(label + " 期望" + hex(expected) + "，实际" + hex(actual));
    }

    void encode_examples()
    {
        check_encoded(encode_velocity({0.5, 0.0, 0.3}, 0), examples::velocity, "§4.1");
        check_encoded(encode_action(Action::Deliver, 0), examples::action, "§4.2");
        check_encoded(encode_ack({0x0011, 1}, 0), examples::vision_ack, "§4.3");
    }

    void encode_boundaries()
    {
        // 使用协议附录的 CRC 参考算法独立生成检查向量。
        check_encoded(encode_velocity({-0.5, 1.25, -2.0}, 255),
                      {0xA5, 0x0C, 0x00, 0xFF, 0x4D, 0x01, 0x00,
                       0x00, 0x00, 0x00, 0xBF, 0x00, 0x00, 0xA0, 0x3F, 0x00, 0x00, 0x00, 0xC0,
                       0x1A, 0x80}, "有符号速度与 seq=255");
        check_encoded(encode_action(Action::Stop, 255),
                      {0xA5, 0x01, 0x00, 0xFF, 0x5D, 0x02, 0x00, 0x02, 0x43, 0x34}, "Stop");
        check_encoded(encode_ack({0x1234, 254}, 128),
                      {0xA5, 0x03, 0x00, 0x80, 0xAB, 0x03, 0x00, 0x34, 0x12, 0xFE, 0x51, 0xB3},
                      "ACK cmd_id 高字节与两个独立序号");
    }

    template <typename T>
    T decode(const Frame &frame)
    {
        const auto message = decode_frame(frame);
        test::check(message && std::holds_alternative<T>(*message),
                    "cmd_id=" + std::to_string(frame.cmd_id) + " 未返回预期消息类型");
        return std::get<T>(*message);
    }

    void decode_enums()
    {
        const Mode modes[]{Mode::Manual, Mode::Auto, Mode::Fault};
        const Event events[]{Event::Deliverable, Event::CannotDeliver, Event::Delivered};
        for (uint8_t value = 0; value < 3; ++value)
        {
            test::check(decode<ModeChanged>({0x0011, 0, {value}}).mode == modes[value],
                        "mode=" + std::to_string(value));
            const uint8_t event_value = value + 1;
            test::check(decode<EventReported>({0x0013, 0, {event_value}}).event == events[value],
                        "event=" + std::to_string(event_value));
        }
    }

    void check_feedback(const Frame &frame, const VelocityFeedback &expected)
    {
        const auto actual = decode<VelocityFeedback>(frame);
        test::check(std::abs(actual.vx - expected.vx) < 1e-12, "速度反馈 vx 换算");
        test::check(std::abs(actual.vy - expected.vy) < 1e-12, "速度反馈 vy 换算");
        test::check(std::abs(actual.omega - expected.omega) < 1e-12, "速度反馈 omega 换算");
    }

    void decode_feedback()
    {
        check_feedback({0x0014, 0, {0x88, 0x13, 0x00, 0x00, 0x2C, 0x01}}, {0.5, 0, 0.3});
        check_feedback({0x0014, 7, {0x00, 0x80, 0xFF, 0x7F, 0xFF, 0xFF}}, {-3.2768, 3.2767, -0.001});
        check_feedback({0x0014, 8, {0xFF, 0x7F, 0x00, 0x80, 0x00, 0x80}}, {3.2767, -3.2768, -32.768});
    }

    void reject_invalid_payloads()
    {
        for (uint16_t cmd_id : {0x0011, 0x0013})
        {
            test::check(!decode_frame({cmd_id, 0, {}}), "模式/事件空 payload");
            test::check(!decode_frame({cmd_id, 0, {1, 2}}), "模式/事件超长 payload");
            test::check(!decode_frame({cmd_id, 0, {255}}), "模式/事件非法枚举");
        }
        test::check(!decode_frame({0x0011, 0, {3}}), "超出 mode 上界");
        test::check(!decode_frame({0x0013, 0, {0}}), "低于 event 下界");
        test::check(!decode_frame({0x0013, 0, {4}}), "超出 event 上界");
        test::check(!decode_frame({0x0014, 0, Bytes(5)}), "速度反馈短一字节");
        test::check(!decode_frame({0x0014, 0, Bytes(7)}), "速度反馈长一字节");
    }

    void ignore_unsupported_messages()
    {
        const Frame frames[]{
            {0x0001, 0, Bytes(12)}, {0x0002, 0, {1}}, {0x0003, 0, {0x11, 0, 1}},
            {0x0012, 0, {2, 0, 1}}, {0x0200, 0, {1}}};
        for (const auto &frame : frames)
            test::check(!decode_frame(frame), "意外产出 Message，cmd_id=" + std::to_string(frame.cmd_id));
    }
}

int main()
{
    return test::run({{"§4.1–§4.3 逐字节编码", encode_examples},
                      {"有符号速度、Stop、ACK 小端和非零序号", encode_boundaries},
                      {"模式和事件的全部有效枚举", decode_enums},
                      {"速度反馈单位和 int16 边界", decode_feedback},
                      {"异常 payload 长度和枚举", reject_invalid_payloads},
                      {"不产出应用消息的 cmd_id", ignore_unsupported_messages}});
}
