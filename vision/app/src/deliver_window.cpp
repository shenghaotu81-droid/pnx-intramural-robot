// 单帧窗口与卡边共用同一份位置、航向和速度判定。
#include "deliver_window.hpp"

#include "controller/yaw_filter.hpp"

#include <cmath>

namespace app
{
    DeliverWindow in_deliver_window(const controller::CurrentState &current,
                                    const adapter::AdapterConfig &adapter, const AppConfig &config)
    {
        DeliverWindow window;
        if (current.target_position)
        {
            const auto &p = *current.target_position;
            const auto &goal = adapter.follow_target_position;
            window.error = controller::Vec2{p.x - goal.x, p.y - goal.y};
            window.x_ok = std::abs(window.error->x) <= config.deliver_tolerance_x_m;
            window.y_ok = std::abs(window.error->y) <= config.deliver_tolerance_y_m;
        }
        if (current.target_heading)
        {
            window.heading_error = controller::wrap_angle(
                *current.target_heading - adapter.follow_target_heading);
            window.heading_ok = std::abs(*window.heading_error) <= config.deliver_heading_tolerance_rad;
        }
        if (current.target_velocity)
        {
            // 保留自车转动分量，与前馈使用的补偿速度分开。
            const auto &v = *current.target_velocity;
            window.speed = std::hypot(v.x, v.y);
            window.speed_ok = *window.speed < config.deliver_relative_speed_max_mps;
        }
        return window;
    }
} // namespace app
