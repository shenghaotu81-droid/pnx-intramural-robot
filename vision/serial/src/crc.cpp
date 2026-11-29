// CRC 校验实现：crc8 + crc16
#include "serial/crc.hpp"

namespace serial
{
    // 逐字节、逐位算CRC校验值
    // 反射版逐位 CRC8：初值 0xFF，多项式 0x31（反射 0x8C），从最低位开始处理。
    uint8_t crc8(const uint8_t *data, std::size_t len)
    {
        uint8_t crc = 0xFF;
        for (std::size_t i = 0; i < len; ++i) // 逐字节处理
        {
            crc ^= data[i];
            for (int bit = 0; bit < 8; ++bit) // 二进制多项式除法，一次处理一位
            {
                if (crc & 0x01) // 判断最低位
                {
                    crc = (crc >> 1) ^ 0x8C;
                }
                else
                {
                    crc >>= 1;
                }
            }
        }
        return crc;
    }

    // 反射版逐位 CRC16：初值 0xFFFF，多项式 0x1021（反射 0x8408），从最低位开始处理。
    uint16_t crc16(const uint8_t *data, std::size_t len)
    {
        uint16_t crc = 0xFFFF;
        for (std::size_t i = 0; i < len; ++i)
        {
            crc ^= data[i];
            for (int bit = 0; bit < 8; ++bit)
            {
                if (crc & 0x0001)
                {
                    crc = (crc >> 1) ^ 0x8408;
                }
                else
                {
                    crc >>= 1;
                }
            }
        }
        return crc;
    }
}
