// 测试用 MaixCDK I2C 接口。读操作按测试给定的芯片响应返回。
#pragma once

#include <cstdint>
#include <vector>

namespace maix
{
    struct Bytes
    {
        explicit Bytes(std::vector<std::uint8_t> bytes) : storage(bytes), data(storage.data()) {}

        std::vector<std::uint8_t> storage;
        std::uint8_t *data;
    };
} // namespace maix

namespace maix::peripheral::i2c
{
    enum class Mode { MASTER };

    class I2C
    {
      public:
        I2C(int id, Mode mode, int freq);
        int writeto_mem(int addr, int reg, const std::uint8_t *value, int len);
        Bytes *readfrom_mem(int addr, int reg, int len);
    };
} // namespace maix::peripheral::i2c
