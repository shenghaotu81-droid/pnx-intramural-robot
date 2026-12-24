// QMI8658C 寄存器初始化、读取和零偏校准，使用 MaixCDK I2C。
#include "gyro/gyro.hpp"

#include <maix_i2c.hpp>

#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>

namespace gyro
{
    namespace
    {
        using maix::peripheral::i2c::I2C;
        using namespace std::chrono_literals;

        // 板载总线、芯片寄存器和 ±256 °/s 对应的灵敏度。
        constexpr int bus_id = 4;
        constexpr int address = 0x6b;
        constexpr int who_am_i = 0x00;
        constexpr int ctrl1 = 0x02;
        constexpr int ctrl3 = 0x04;
        constexpr int ctrl7 = 0x08;
        constexpr int gyro_x_low = 0x3b;
        constexpr double counts_per_dps = 128.0;
        constexpr double radians_per_degree = 3.14159265358979323846 / 180.0;
    } // namespace

    Gyro::Gyro(const GyroConfig &config)
    try : config_(config),
          bus_(std::make_unique<I2C>(bus_id, maix::peripheral::i2c::Mode::MASTER, 400000))
    {
        const std::unique_ptr<maix::Bytes> id(bus_->readfrom_mem(address, who_am_i, 1));
        if (!id || id->data[0] != 0x05)
            throw std::runtime_error("WHO_AM_I");

        const auto write = [&](int reg, std::uint8_t value)
        {
            if (bus_->writeto_mem(address, reg, &value, 1) != 1)
                throw std::runtime_error("REGISTER_WRITE");
        };

        // 先停采样，再设置地址自增、低字节优先、±256 °/s 和 250 Hz。最后只开启陀螺。
        write(ctrl7, 0x00);
        write(ctrl1, 0x40);
        write(ctrl3, 0x45);
        write(ctrl7, 0x02);
        // 手册给出的唤醒和稳定时间为 150 ms + 3/ODR。
        std::this_thread::sleep_for(200ms);
    }
    catch (const std::exception &error)
    {
        throw std::runtime_error(std::string("GYRO_OPEN_FAILED:") + error.what());
    }

    Gyro::~Gyro() = default;

    std::optional<int> Gyro::read_counts()
    {
        // 一次连读三轴低、高字节。I2C 失败返回空，同一帧不重试。
        const std::unique_ptr<maix::Bytes> sample(bus_->readfrom_mem(address, gyro_x_low, 6));
        if (!sample)
            return std::nullopt;

        const int offset = 2 * static_cast<int>(config_.axis);
        const int bits = sample->data[offset] | (sample->data[offset + 1] << 8);
        return bits < 0x8000 ? bits : bits - 0x10000;
    }

    void Gyro::calibrate()
    {
        double sum = 0.0;
        for (int i = 0; i < config_.calibration_samples; ++i)
        {
            // 250 Hz 的采样周期约 4 ms，校准按 5 ms 间隔读取。
            if (i > 0)
                std::this_thread::sleep_for(5ms);
            const auto counts = read_counts();
            if (!counts)
                throw std::runtime_error("GYRO_CALIBRATION_READ_FAILED");
            sum += *counts;
        }
        bias_counts_ = sum / config_.calibration_samples;
    }

    std::optional<double> Gyro::read()
    {
        const auto counts = read_counts();
        if (!counts)
            return std::nullopt;
        const double omega =
            (*counts - bias_counts_) * config_.sign * radians_per_degree / counts_per_dps;
        return omega * config_.scale;
    }
} // namespace gyro
