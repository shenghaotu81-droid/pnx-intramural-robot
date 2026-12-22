// 五个动作的内部接口，供 StateMachine::tick 调用。
#pragma once

#include "actions_config.hpp"
#include "adapter/types.hpp"
#include "controller/controller.hpp"
#include "localization/localizer.hpp"

#include <optional>

namespace app
{
    // 边走边对，不加航向死区。缺位置时平移为零，未锚定时角速度为零。
    controller::Command follow(const controller::Controller &controller,
                               const adapter::AdapterOutput &target, std::optional<double> heading);

    // 未锚定时单向转。锚定后到左右界反向，reversed 记录相对配置转速的方向。
    controller::Command search_rotate(const ActionsConfig &config, double scan_angular_velocity,
                                      std::optional<double> heading, bool &reversed);

    // 平移时保持进入动作或首次锚定时的朝向，换向不重取保持角。未锚定时角速度为零。
    controller::Command search_lateral(const controller::Controller &controller,
                                       const ActionsConfig &config, std::optional<double> heading,
                                       std::optional<double> &held_heading);

    // 原地对准，航向误差在死区内或未锚定时给零速。
    controller::Command align(const controller::Controller &controller,
                              const controller::DesiredState &desired,
                              std::optional<double> heading, double heading_deadband);

    // 位置 P 环按 d 与期望位置 x 的差双向调距，vy 为零，不加前馈。
    // 航向 P 环保持期望朝向，死区内只清零角速度。当前目标的 d 无效时传空，返回零速。
    controller::Command backup(const controller::Controller &controller,
                               const controller::DesiredState &desired,
                               const std::optional<localization::State> &state,
                               double heading_deadband);
} // namespace app
