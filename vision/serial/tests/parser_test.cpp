#include "serial/codec.hpp"

#include "protocol_examples.hpp"
#include "test_support.hpp"

namespace
{
    using examples::Bytes;
    using serial::Frame;
    using serial::Parser;

    const Bytes fault{0xA5, 0x01, 0x00, 0x00, 0x68, 0x11, 0x00, 0x02, 0x4D, 0x89};

    void feed(Parser &parser, const Bytes &bytes)
    {
        parser.feed(bytes.data(), bytes.size());
    }

    void check_frame(Parser &parser, const Frame &expected, const std::string &label)
    {
        const auto actual = parser.next_frame();
        test::check(actual.has_value(), label + " 未取到完整帧");
        test::check(actual->cmd_id == expected.cmd_id, label + " cmd_id 错误");
        test::check(actual->seq == expected.seq, label + " seq 错误");
        test::check(actual->payload == expected.payload, label + " payload 字节错误");
    }

    void check_fault_recovery(const Bytes &prefix)
    {
        Parser parser;
        feed(parser, prefix);
        test::check(!parser.next_frame(), "坏帧或未完整帧不应被返回");
        feed(parser, fault);
        check_frame(parser, {0x0011, 0, {2}}, "恢复后的 Fault");
        test::check(!parser.next_frame(), "应已清空可解析帧");
    }

    void parse_examples()
    {
        const struct
        {
            const Bytes &wire;
            Frame frame;
        } cases[]{
            {examples::velocity, {0x0001, 0, {0, 0, 0, 0x3F, 0, 0, 0, 0, 0x9A, 0x99, 0x99, 0x3E}}},
            {examples::action, {0x0002, 0, {1}}},
            {examples::vision_ack, {0x0003, 0, {0x11, 0, 1}}},
            {examples::mode, {0x0011, 0, {1}}},
            {examples::control_ack, {0x0012, 0, {2, 0, 1}}},
            {examples::event, {0x0013, 0, {1}}},
            {examples::feedback, {0x0014, 0, {0x88, 0x13, 0, 0, 0x2C, 1}}},
        };
        Parser parser;
        Bytes stream{0x00, 0x01, 0xFF}; // SOF 前的垃圾字节
        for (const auto &example : cases)
            stream.insert(stream.end(), example.wire.begin(), example.wire.end());
        feed(parser, stream);
        for (const auto &example : cases)
            check_frame(parser, example.frame, "§4 算例 cmd_id=" + std::to_string(example.frame.cmd_id));
        test::check(!parser.next_frame(), "七个算例之后没有额外帧");
    }

    void fragmented_frames()
    {
        for (std::size_t split = 1; split < fault.size(); ++split)
        {
            Parser parser;
            parser.feed(fault.data(), split);
            const auto label = "分段位置 " + std::to_string(split);
            test::check(!parser.next_frame(), label + " 半帧被提前返回");
            test::check(!parser.next_frame(), label + " 无新字节时仍应等帧");
            parser.feed(fault.data() + split, fault.size() - split);
            check_frame(parser, {0x0011, 0, {2}}, label);
        }

        Parser parser;
        for (std::size_t i = 0; i + 1 < examples::feedback.size(); ++i)
        {
            parser.feed(examples::feedback.data() + i, 1);
            test::check(!parser.next_frame(), "逐字节输入时反馈帧被提前返回");
        }
        parser.feed(&examples::feedback.back(), 1);
        check_frame(parser, {0x0014, 0, {0x88, 0x13, 0, 0, 0x2C, 1}}, "逐字节速度反馈");
    }

    void parsed_fields_drive_reencoding()
    {
        Parser parser;
        feed(parser, examples::vision_ack);
        const auto frame = parser.next_frame();
        test::check(frame && frame->cmd_id == 0x0003 && frame->payload.size() == 3,
                    "往返的 ACK 输入有误");
        const uint16_t cmd_id = static_cast<uint16_t>(frame->payload[0] | (frame->payload[1] << 8));
        const serial::Ack ack{cmd_id, frame->payload[2]};
        test::check(serial::encode_ack(ack, frame->seq) == examples::vision_ack, "ACK 往返字节有误");
    }

    void reject_bad_header_crc_immediately()
    {
        // 原 CRC8 是 0xF2。只给坏帧头和下一个好帧，总长远小于坏帧头声明的 73 字节。
        check_fault_recovery({0xA5, 0x40, 0x00, 0x00, 0x00});
    }

    void reject_bad_frame_crc()
    {
        Bytes corrupt = examples::mode;
        corrupt.back() ^= 0x01;
        check_fault_recovery(corrupt);
    }

    void enforce_length_bounds()
    {
        // 两个帧头的 CRC8 都有效，长度分别为 65 和 256。
        check_fault_recovery({0xA5, 0x41, 0x00, 0x2A, 0x04});
        check_fault_recovery({0xA5, 0x00, 0x01, 0x2A, 0x5A});

        Parser parser;
        feed(parser, {0xA5, 0x00, 0x00, 0x09, 0x5F, 0x11, 0x00, 0xBC, 0xDA});
        check_frame(parser, {0x0011, 9, {}}, "data_length=0 的结构合法帧");
    }

    void skip_unknown_at_max_length()
    {
        // 未知 ID、64 B payload。payload 内的完整模式帧不可从外层帧中被误取。
        Bytes unknown{0xA5, 0x40, 0x00, 0x29, 0x4D, 0x34, 0x12};
        unknown.insert(unknown.end(), examples::mode.begin(), examples::mode.end());
        unknown.resize(7 + 64, 0);
        unknown.insert(unknown.end(), {0x23, 0x47});
        check_fault_recovery(unknown);
    }

    void preserve_sequences()
    {
        const Bytes mode_255{0xA5, 0x01, 0x00, 0xFF, 0x5D, 0x11, 0x00, 0x01, 0x29, 0x6C};
        Parser parser;
        feed(parser, mode_255);
        feed(parser, fault);
        feed(parser, fault);
        check_frame(parser, {0x0011, 255, {1}}, "回绕前");
        check_frame(parser, {0x0011, 0, {2}}, "回绕后");
        check_frame(parser, {0x0011, 0, {2}}, "重复帧由板端处理");
        test::check(!parser.next_frame(), "序列之后没有额外帧");
    }
}

int main()
{
    return test::run({{"七个协议算例与粘包、噪声", parse_examples},
                      {"跨任意位置分包与逐字节输入", fragmented_frames},
                      {"ACK 解析后重新编码", parsed_fields_drive_reencoding},
                      {"坏 CRC8 帧头立即重同步", reject_bad_header_crc_immediately},
                      {"坏 CRC16 帧后恢复", reject_bad_frame_crc},
                      {"长度下界与越界", enforce_length_bounds},
                      {"最大长度的未知帧完整跳过", skip_unknown_at_max_length},
                      {"保留 255→0 和重复序号", preserve_sequences}});
}
