// 表驱动编解码 + 帧解析的声明
// 表驱动编解码 + 帧解析
// Frame + encode_* + decode_frame + Parser
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "serial/types.hpp"

namespace serial
{
    // 完整帧：cmd_id + seq + payload。payload 只含 data 字节，不含帧头、cmd_id、CRC。
    struct Frame
    {
        uint16_t cmd_id; // 2字节
        uint8_t seq;  // 1字节
        std::vector<uint8_t> payload;  // 消息的实际内容
    };

    // 编码：消息 + seq → 完整帧字节（帧头 + cmd_id + data + CRC16）。
    std::vector<uint8_t> encode_velocity(const VelocityCommand &command, uint8_t seq);
    std::vector<uint8_t> encode_action(Action action, uint8_t seq);
    std::vector<uint8_t> encode_ack(const Ack &ack, uint8_t seq);

    // 解码：完整帧 → Message。payload 长度与 cmd_id 不符返回 std::nullopt。
    std::optional<Message> decode_frame(const Frame &frame);

    // 帧解析器：喂字节，取完整帧。
    class Parser
    {
      public:
        // 喂入新收到的字节。
        void feed(const uint8_t *data, std::size_t len);

        // 取出一条完整帧；无完整帧返回 std::nullopt。
        // 坏 CRC / data_length > 64 / 未知 cmd_id 的帧直接丢弃并回到等 SOF。
        std::optional<Frame> next_frame();

      private:
        std::vector<uint8_t> buffer_; // 已收到但尚未拼成完整帧的字节
    };

} // namespace serial