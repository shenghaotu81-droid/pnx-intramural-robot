// crc8、crc16 声明
// CRC 校验
// crc8 + crc16
#pragma once

#include <cstddef>
#include <cstdint>

namespace serial
{
    // CRC8：多项式 0x31（反射 0x8C），初值 0xFF。校帧头前 4 字节（SOF + data_length + seq）。
    uint8_t crc8(const uint8_t *data, std::size_t len);

    // CRC16：多项式 0x1021（反射 0x8408），初值 0xFFFF。校 SOF 起至 data 末尾，小端存放。
    uint16_t crc16(const uint8_t *data, std::size_t len);
} // namespace serial
