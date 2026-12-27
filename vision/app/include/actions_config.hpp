// 动作参数：平移搜索速度和静态动作航向死区。
#pragma once

namespace app
{
    // 以下默认值待实车调。
    struct ActionsConfig
    {
        double search_lateral_velocity = -0.1;    // 平移搜索速度，m/s，向右为负
        double heading_deadband = 0.05;           // 静态动作航向死区，rad
    };
} // namespace app
