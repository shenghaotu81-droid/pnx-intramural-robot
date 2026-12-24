// MaixCAM-Pro 板载陀螺仪，输出车体系绕竖直轴的角速度。
#pragma once

#include "gyro/config.hpp"

#include <memory>
#include <optional>

namespace maix::peripheral::i2c
{
    class I2C;
}

namespace gyro
{
    class Gyro
    {
      public:
        // 打开并配置板载 QMI8658。器件初始化失败时抛 std::runtime_error。
        explicit Gyro(const GyroConfig &config);
        ~Gyro();

        // 车体静止时取样求零偏。采样失败时抛 std::runtime_error。
        void calibrate();

        // 扣除零偏并按 scale 修正角速度，单位 rad/s，俯视逆时针为正。读取失败时返回空。
        std::optional<double> read();

      private:
        std::optional<int> read_counts();

        GyroConfig config_;
        std::unique_ptr<maix::peripheral::i2c::I2C> bus_;
        double bias_counts_ = 0.0;
    };
} // namespace gyro
