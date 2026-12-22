// ControllerConfig 包含位置、前馈、航向增益及 yaw 滤波参数。

#pragma once

namespace controller
{

    // 位置和航向 P 增益单位是 1/s（位置误差 m → 速度 m/s，航向误差 rad → 角速度 rad/s）。
    struct PositionConfig
    {
        double gain_x = 3.0;             // 纵向位置 P 增益，1/s
        double gain_y = 3.0;             // 横向位置 P 增益，1/s
        double feedforward_gain_x = 1.0; // 纵向速度前馈系数，无量纲，0 关闭，1 全量
        double feedforward_gain_y = 1.0; // 横向速度前馈系数，无量纲，0 关闭，1 全量
    };

    struct HeadingConfig
    {
        double gain = 3.0; // 航向环 P 增益，3/s
    };

    struct YawFilterConfig
    {
        double gate_threshold = 0.17; // 门控阈值，rad，约 10°
        double alpha = 0.5;           // EMA 平滑系数，0~1
        double reacquire_spread_rad = 0.05; // 重捕窗口允许的最大两两包角差，单位为 rad。
    };

    struct ControllerConfig
    {
        PositionConfig position;    // 位置环和速度前馈参数
        HeadingConfig heading;      // 航向环参数
        YawFilterConfig yaw_filter; // yaw 滤波参数
    };

} // namespace controller
