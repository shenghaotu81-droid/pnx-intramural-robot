#include "serial/crc.hpp"

#include "protocol_examples.hpp"
#include "test_support.hpp"

namespace
{
    void empty_input()
    {
        test::check(serial::crc8(nullptr, 0) == 0xFF, "CRC8 初值应为 0xFF");
        test::check(serial::crc16(nullptr, 0) == 0xFFFF, "CRC16 初值应为 0xFFFF");
    }

    void standard_vector()
    {
        const uint8_t input[]{'1', '2', '3', '4', '5', '6', '7', '8', '9'};
        test::check(serial::crc8(input, sizeof(input)) == 0x0B, "CRC8 应为 0x0B");
        test::check(serial::crc16(input, sizeof(input)) == 0x6F91, "CRC16 应为 0x6F91");
    }

    void velocity_example()
    {
        test::check(serial::crc8(examples::velocity.data(), 4) == 0x78, "帧头 CRC8 应为 0x78");
        test::check(serial::crc16(examples::velocity.data(), 19) == 0xB827,
                    "帧 CRC16 应为 0xB827");
    }
}

int main()
{
    return test::run({{"空输入", empty_input},
                      {"123456789", standard_vector},
                      {"协议 §4.1 的帧头与整帧", velocity_example}});
}
