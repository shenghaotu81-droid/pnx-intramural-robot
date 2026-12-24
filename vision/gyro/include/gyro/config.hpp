// 竖直转轴、正方向、启动零偏校准和角速度比例。
#pragma once

namespace gyro
{
    enum class Axis { X, Y, Z };

    struct GyroConfig
    {
        Axis axis = Axis::Z;            // 车体竖直转轴对应的芯片轴
        int sign = 1;                  // 左转读数为正填 1，反之填 -1
        int calibration_samples = 200; // 启动静止采样数，须为正数
        double scale = 1.0;            // 扣除零偏后的角速度修正系数，须为正数
    };
} // namespace gyro
