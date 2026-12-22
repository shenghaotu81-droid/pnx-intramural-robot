// 五个动作的速度计算，接口见 src/actions.hpp。
#include "actions.hpp"

#include "controller/yaw_filter.hpp"

#include <cmath>

namespace app
{
    namespace
    {
        // 与控制器按同一方向包角，死区边界仍由航向 P 环纠偏。
        bool in_deadband(double heading, const controller::DesiredState &desired, double deadband)
        {
            return desired.target_heading &&
                   std::abs(controller::wrap_angle(*desired.target_heading - heading)) < deadband;
        }
    } // namespace

    controller::Command follow(const controller::Controller &controller,
                               const adapter::AdapterOutput &target, std::optional<double> heading)
    {
        // 未锚定时只关航向环。缺位置时控制器自动将平移置零。
        auto desired = target.desired;
        if (!heading)
            desired.target_heading.reset();
        return controller.compute(target.current, desired, heading.value_or(0.0));
    }

    controller::Command search_rotate(const ActionsConfig &config, double scan_angular_velocity,
                                      std::optional<double> heading, bool &reversed)
    {
        // 左转时 θ 减小。到左界要右转，到右界要左转，配置的初始转速可正可负。
        if (!heading)
            reversed = false;
        else if (*heading <= config.search_rotate_min_heading)
            reversed = scan_angular_velocity > 0.0;
        else if (*heading >= config.search_rotate_max_heading)
            reversed = scan_angular_velocity < 0.0;

        return {{}, reversed ? -scan_angular_velocity : scan_angular_velocity};
    }

    controller::Command search_lateral(const controller::Controller &controller,
                                       const ActionsConfig &config, std::optional<double> heading,
                                       std::optional<double> &held_heading)
    {
        // 进入动作时未锚定就等到首次锚定，平移换向不重取保持角。
        if (!held_heading)
            held_heading = heading;

        controller::DesiredState desired{};
        desired.target_heading = held_heading;
        auto command = align(controller, desired, heading, config.heading_deadband);
        command.velocity.y = config.search_lateral_velocity;
        return command;
    }

    controller::Command align(const controller::Controller &controller,
                              const controller::DesiredState &desired,
                              std::optional<double> heading, double heading_deadband)
    {
        if (!heading || in_deadband(*heading, desired, heading_deadband))
            return {};

        return controller.compute({}, desired, *heading);
    }

    controller::Command backup(const controller::Controller &controller,
                               const controller::DesiredState &desired,
                               const std::optional<localization::State> &state,
                               double heading_deadband)
    {
        if (!state)
            return {};

        // 用 d 作纵向位置，不传表观速度。只保留纵向调距和航向纠偏。
        controller::CurrentState current{};
        current.target_position = controller::Vec2{state->lateral_distance, 0.0};
        auto command = controller.compute(current, desired, state->heading);
        command.velocity.y = 0.0;
        if (in_deadband(state->heading, desired, heading_deadband))
            command.angular_velocity = 0.0;
        return command;
    }
} // namespace app
