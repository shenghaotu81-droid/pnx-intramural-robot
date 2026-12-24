// 竖直转轴、正方向和启动零偏校准参数。
#pragma once

namespace gyro
{
    enum class Axis { X, Y, Z };

    struct GyroConfig
    {
        Axis axis = Axis::Z;            // 车体竖直转轴对应的芯片轴
        int sign = 1;                  // 左转读数为正填 1，反之填 -1
        int calibration_samples = 200; // 启动静止采样数，须为正数
    };
} // namespace gyro
