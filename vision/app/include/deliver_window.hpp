// MARK 单帧投放窗口。
#pragma once

#include "app_config.hpp"
#include "controller/types.hpp"

#include <optional>

namespace app
{
    // 位置误差为车体系实测位置减期望位置（m），航向误差为 θ 减期望航向（rad），
    // 比较前将角差包到 [-π, π]。表观速度（m/s）缺失或不可投时窗口不成立。
    // 调用方确认本帧 MARK 实测和 θ 有效，并负责连续计数。
    bool in_deliver_window(const controller::Vec2 &position_error, double heading_error,
                           const std::optional<controller::Vec2> &target_velocity,
                           bool deliverable, const AppConfig &config);
} // namespace app
