// 主程序速度限制：Follow 航向限幅和所有动作的分轴线速度限速。
#pragma once

#include "app_config.hpp"
#include "adapter/types.hpp"
#include "controller/types.hpp"

namespace app
{
    // 仅在 Follow 有本帧实测位置时调用。current 提供车体系目标位置、表观速度和自车速度。
    // dt_s 为相邻有效视觉帧的间隔（s），首帧或间隔无效时用 1/23 s。
    // 只削弱会推目标出画的角速度（rad/s）。无有效方位或限幅关闭时原样返回。
    double limit_follow_omega(double omega, adapter::Target target,
                              const controller::CurrentState &current, double dt_s,
                              const AppConfig &config);

    // 按车体系 x、y 两轴分别限制线速度（m/s），保留方向。
    controller::Vec2 limit_velocity(controller::Vec2 velocity, const AppConfig &config);
} // namespace app
