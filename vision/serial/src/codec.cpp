// 表驱动编解码 + 帧解析的实现
#include "serial/codec.hpp"

#include "serial/crc.hpp"

#include <algorithm>
#include <cstring>

namespace serial
{
    namespace
    {
        // 组一帧：cmd_id + data + seq → 完整帧字节（帧头 + cmd_id + data + CRC16）。
        std::vector<uint8_t> build_frame(uint16_t cmd_id, const uint8_t *data, std::size_t len,
                                         uint8_t seq)
        {
            std::vector<uint8_t> frame;
            frame.reserve(9 + len);
            frame.push_back(0xA5);                                    // SOF
            frame.push_back(static_cast<uint8_t>(len & 0xFF));        // data_length 低字节，小端
            frame.push_back(static_cast<uint8_t>((len >> 8) & 0xFF)); // data_length 高字节
            frame.push_back(seq);
            frame.push_back(0x00);                                       // CRC8 占位，算完再回填
            frame.push_back(static_cast<uint8_t>(cmd_id & 0xFF));        // cmd_id 低字节，小端
            frame.push_back(static_cast<uint8_t>((cmd_id >> 8) & 0xFF)); // cmd_id 高字节
            frame.insert(frame.end(), data, data + len);
            frame[4] = crc8(frame.data(), 4);                       // CRC8：校帧头前 4 字节
            const uint16_t crc = crc16(frame.data(), frame.size()); // CRC16：校 SOF 起至 data 末尾
            frame.push_back(static_cast<uint8_t>(crc & 0xFF));      // CRC16 低字节，小端
            frame.push_back(static_cast<uint8_t>((crc >> 8) & 0xFF)); // CRC16 高字节
            return frame;
        }

        // 协议定义的 7 条消息。
        bool is_known_cmd_id(uint16_t cmd_id)
        {
            switch (cmd_id)
            {
            case 0x0001:
            case 0x0002:
            case 0x0003:
            case 0x0011:
            case 0x0012:
            case 0x0013:
            case 0x0014:
                return true;
            default:
                return false;
            }
        }
    } // namespace

    // 编码：消息 + seq → 完整帧字节（帧头 + cmd_id + data + CRC16）。
    std::vector<uint8_t> encode_velocity(const VelocityCommand &command, uint8_t seq)
    {
        uint8_t data[12];
        const float vx = static_cast<float>(command.vx);
        const float vy = static_cast<float>(command.vy);
        const float omega = static_cast<float>(command.omega);
        // memcpy 是按字节拷贝内存：memcpy(目标, 来源, 字节数)，把来源地址起的 n 个字节原样复制到目标地址，不解释、不转换，只拷字节。
        // 本机是小端，拷出来的字节序就是线上的小端。
        std::memcpy(data, &vx, sizeof(vx));
        std::memcpy(data + 4, &vy, sizeof(vy));
        std::memcpy(data + 8, &omega, sizeof(omega));
        return build_frame(0x0001, data, sizeof(data), seq);
    }

    std::vector<uint8_t> encode_action(Action action, uint8_t seq)
    {
        const uint8_t data[1] = {static_cast<uint8_t>(action)};
        return build_frame(0x0002, data, sizeof(data), seq);
    }

    // 编 0x0003 ACK（视觉 → 控制）。库只发 0x0003，0x0012 是控制侧发的、由 poll() 内部匹配。
    std::vector<uint8_t> encode_ack(const Ack &ack, uint8_t seq)
    {
        uint8_t data[3];
        data[0] = static_cast<uint8_t>(ack.cmd_id & 0xFF); // 被确认消息的 cmd_id，低字节，小端
        data[1] = static_cast<uint8_t>((ack.cmd_id >> 8) & 0xFF); // 高字节
        data[2] = ack.ack_seq;
        return build_frame(0x0003, data, sizeof(data), seq);
    }

    // 解码：完整帧（已解析好的 Frame）→ 消息（cmd_id + data），对不上返回 std::nullopt。
    std::optional<Message> decode_frame(const Frame &frame)
    {
        switch (frame.cmd_id)
        {
        case 0x0011: // 模式切换（控制->视觉）
        {
            if (frame.payload.size() != 1)
                return std::nullopt;
            const uint8_t value = frame.payload[0];
            if (value > 2)
                return std::nullopt;
            return ModeChanged{static_cast<Mode>(value)};
        }
        case 0x0013: // 事件上报（控制->视觉）
        {
            if (frame.payload.size() != 1)
                return std::nullopt;
            const uint8_t value = frame.payload[0];
            if (value < 1 || value > 3)
                return std::nullopt;
            return EventReported{static_cast<Event>(value)};
        }
        case 0x0014: // 速度反馈（控制->视觉）
        {
            if (frame.payload.size() != 6)
                return std::nullopt;
            int16_t vx_raw;
            int16_t vy_raw;
            int16_t omega_raw;
            std::memcpy(&vx_raw, frame.payload.data(), sizeof(vx_raw));
            std::memcpy(&vy_raw, frame.payload.data() + 2, sizeof(vy_raw));
            std::memcpy(&omega_raw, frame.payload.data() + 4, sizeof(omega_raw));
            VelocityFeedback feedback;
            // 单位换算：vx、vy ×0.0001 → m/s，ω ×0.001 → rad/s。
            feedback.vx = vx_raw * 0.0001; // int16，0.1 mm/s → m/s
            feedback.vy = vy_raw * 0.0001;
            feedback.omega = omega_raw * 0.001; // int16，1 mrad/s → rad/s
            return feedback;
        }
        default:
            // 纯编解码（字节 ↔ 消息，不碰状态）和有状态的协议逻辑（匹配、去重、重发、超时）分开。
            // 0x0012 ACK 由 poll() 按待确认动作匹配（ActionAcked / ActionFailed），不在这里翻译；其余（0x0001/0x0002/0x0003、未知）直接丢。
            return std::nullopt;
        }
    }

    void Parser::feed(const uint8_t *data, std::size_t len)
    {
        // 把新收到的字节追加到 buffer_ 末尾（等凑成完整帧再由 next_frame 取走）。
        buffer_.insert(buffer_.end(), data, data + len); // [data, data + len)
    }

    std::optional<Frame> Parser::next_frame()
    {
        // 循环找一帧：跳过坏帧和垃圾字节，直到取到完整帧，或确定没有完整帧。
        while (true)
        {
            // 找 SOF，丢掉 SOF 之前的垃圾字节。
            const auto sof = std::find(buffer_.begin(), buffer_.end(), 0xA5);
            if (sof == buffer_.end())
            {
                buffer_.clear(); // 没找到 SOF，丢掉所有字节
                return std::nullopt;
            }
            // 对齐
            buffer_.erase(buffer_.begin(), sof);

            if (buffer_.size() < 5)
                return std::nullopt; // 帧头还没收全，等更多字节（半截的留着）

            const uint16_t data_length = static_cast<uint16_t>(
                buffer_[1] |
                (buffer_[2]
                 << 8)); // 小端（顺序：低字节先发、高字节后发），合成回数值变量（逆操作）
            if (data_length > 64)
            {
                buffer_.erase(buffer_.begin()); // 长度不可信，丢掉 SOF，重新找（重同步）
                continue;
            }

            // 帧头已收全（5 字节），先验 CRC8：错了马上丢 SOF 重找，不用等 body。
            if (crc8(buffer_.data(), 4) !=
                buffer_[4]) // 算前 4 个字节（SOF + data_length + seq）的 CRC8
            {
                buffer_.erase(buffer_.begin()); // CRC8 不对，丢掉 SOF，重新找
                continue;
            }

            const std::size_t frame_len = 9 + data_length; // 帧头 5 + cmd_id 2 + CRC16 2 + data
            if (buffer_.size() < frame_len)
                return std::nullopt; // 整帧还没收全，等更多字节
            
            const uint16_t crc_recv = static_cast<uint16_t>(
                buffer_[7 + data_length] | (buffer_[8 + data_length] << 8)); // 小端
            if (crc16(buffer_.data(), 7 + data_length) != crc_recv)
            {
                buffer_.erase(buffer_.begin()); // CRC16 不对，丢掉 SOF，重新找
                continue;
            }

            const uint16_t cmd_id = static_cast<uint16_t>(buffer_[5] | (buffer_[6] << 8)); // 小端
            if (!is_known_cmd_id(cmd_id))
            {
                // 未知 cmd_id：CRC 已过，按 data_length 整帧跳过。
                buffer_.erase(
                    buffer_.begin(),
                    buffer_.begin() +
                        static_cast<std::ptrdiff_t>(
                            frame_len)); // 两个指针相减的结果的有符号整数类型，用来表示指针或迭代器之间的距离。
                continue;
            }

            Frame frame;
            frame.cmd_id = cmd_id;
            frame.seq = buffer_[3];
            frame.payload.assign(buffer_.begin() + 7,
                                 buffer_.begin() + 7 + static_cast<std::ptrdiff_t>(data_length));
            buffer_.erase(buffer_.begin(),
                          buffer_.begin() + static_cast<std::ptrdiff_t>(frame_len));
            return frame;
        }
    }

} // namespace serial
