// 使用真实配置、寄存器读序和换算逻辑，注入 I2C 应答。
#include "gyro/config_loader.hpp"
#include "gyro/gyro.hpp"
#include "maix_i2c.hpp"

#include <array>
#include <cmath>
#include <deque>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace
{
    std::deque<std::vector<std::uint8_t>> samples;
    std::vector<std::pair<int, int>> writes;
    std::uint8_t chip_id = 0x05;
    bool bad_write = false;
    bool bad_bus = false;

    void check(bool ok, const char *message)
    {
        if (!ok)
            throw std::runtime_error(message);
    }

    template <class Function>
    void check_error(Function call, const char *prefix)
    {
        try
        {
            call();
        }
        catch (const std::runtime_error &error)
        {
            check(std::string(error.what()).find(prefix) == 0, "unexpected error");
            return;
        }
        throw std::runtime_error("expected runtime_error");
    }

    void sample(int x, int y, int z)
    {
        std::vector<std::uint8_t> bytes;
        for (int value : {x, y, z})
        {
            const auto bits = static_cast<std::uint16_t>(value);
            bytes.push_back(bits & 0xff);
            bytes.push_back(bits >> 8);
        }
        samples.push_back(bytes);
    }

    void configuration()
    {
        const auto defaults = gyro::load_gyro_config("../config/gyro.yaml");
        check(defaults.axis == gyro::Axis::Z && defaults.sign == 1 &&
                  defaults.calibration_samples == 200 && defaults.scale == 1.0,
              "default config");
        const auto tuned = gyro::load_gyro_config("config/override.yaml");
        check(tuned.axis == gyro::Axis::Y && tuned.sign == -1 &&
                  tuned.calibration_samples == 2 && tuned.scale == 1.25,
              "overridden config");
        const auto partial = gyro::load_gyro_config("config/partial.yaml");
        check(partial.axis == gyro::Axis::X && partial.sign == 1 &&
                  partial.calibration_samples == 200 && partial.scale == 1.0,
              "partial config");
        check_error([] { gyro::load_gyro_config("config/bad-axis.yaml"); }, "GYRO_CONFIG_INVALID_AXIS");
        check_error([] { gyro::load_gyro_config("config/bad-scale.yaml"); },
                    "GYRO_CONFIG_INVALID_SCALE");
        check_error([] { gyro::load_gyro_config("config/missing.yaml"); }, "GYRO_CONFIG_OPEN_FAILED");
    }

    void reading()
    {
        using gyro::Axis;
        const double rad = std::acos(-1.0) / 180.0;
        for (Axis axis : {Axis::X, Axis::Y, Axis::Z})
        {
            samples.clear();
            writes.clear();
            // Y 轴用配置文件同时验证反向和比例修正，X、Z 轴沿用默认比例。
            const auto config = axis == Axis::Y ? gyro::load_gyro_config("config/override.yaml")
                                                : gyro::GyroConfig{axis, 1, 2};
            gyro::Gyro device(config);
            check(writes == std::vector<std::pair<int, int>>{{8, 0}, {2, 0x40}, {4, 0x45}, {8, 2}},
                  "wrong QMI8658 initialization");
            // 平均零偏分别为 +15、-30、+100 计数。每轴取不同方向的后续角速度。
            sample(10, -40, 80);
            sample(20, -20, 120);
            device.calibrate();
            sample(15, -30, 100);
            check(device.read() == 0.0, "measured zero must stay present");
            samples.emplace_back(); // I2C 失败，本帧无数据
            check(!device.read(), "failed read did not return empty");
            sample(143, -286, -284);
            const std::array<double, 3> expected{rad, 2.5 * rad, -3 * rad};
            const auto omega = device.read();
            check(omega && std::abs(*omega - expected[static_cast<int>(axis)]) < 1e-12,
                  "wrong axis, sign, bias or scale after read failure");
            check(samples.empty(), "incorrect number of reads");
        }
    }

    void failure()
    {
        bad_bus = true;
        check_error([] { gyro::Gyro device({}); }, "GYRO_OPEN_FAILED");
        bad_bus = false;
        chip_id = 0;
        check_error([] { gyro::Gyro device({}); }, "GYRO_OPEN_FAILED:WHO_AM_I");
        chip_id = 0x05;
        bad_write = true;
        check_error([] { gyro::Gyro device({}); }, "GYRO_OPEN_FAILED:REGISTER_WRITE");
        bad_write = false;

        gyro::Gyro device({gyro::Axis::Z, 1, 2});
        sample(0, 0, 1);
        samples.emplace_back();
        check_error([&] { device.calibrate(); }, "GYRO_CALIBRATION_READ_FAILED");
    }
} // namespace

namespace maix::peripheral::i2c
{
    I2C::I2C(int id, Mode mode, int freq)
    {
        check(id == 4 && mode == Mode::MASTER && freq == 400000, "wrong I2C setup");
        if (bad_bus)
            throw std::runtime_error("mock bus unavailable");
    }

    int I2C::writeto_mem(int addr, int reg, const std::uint8_t *value, int len)
    {
        check(addr == 0x6b && len == 1, "wrong register write");
        writes.emplace_back(reg, *value);
        return bad_write ? -1 : len;
    }

    Bytes *I2C::readfrom_mem(int addr, int reg, int len)
    {
        check(addr == 0x6b, "wrong address");
        if (reg == 0 && len == 1)
            return new Bytes({chip_id});
        check(reg == 0x3b && len == 6 && !samples.empty(), "unexpected sample read");
        const auto bytes = samples.front();
        samples.pop_front();
        return bytes.empty() ? nullptr : new Bytes(bytes);
    }
} // namespace maix::peripheral::i2c

int main()
{
    try
    {
        configuration();
        reading();
        failure();
        std::cout << "[PASS] gyro configuration, reading and failure paths\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "[FAIL] " << error.what() << '\n';
        return 1;
    }
}
