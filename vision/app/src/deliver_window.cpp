// 单帧投放窗口，实测资格和连续计数由主程序判断。
#include "deliver_window.hpp"

#include "controller/yaw_filter.hpp"

#include <cmath>

namespace app
{
    bool in_deliver_window(const controller::Vec2 &position_error, double heading_error,
                           const std::optional<controller::Vec2> &target_velocity,
                           bool deliverable, const AppConfig &config)
    {
        if (!deliverable || !target_velocity)
            return false;

        // 位置和航向含边界，表观速度须严格低于上限。保留自车转动分量。
        const double heading = controller::wrap_angle(heading_error);
        const double speed = std::hypot(target_velocity->x, target_velocity->y);
        return std::abs(position_error.x) <= config.deliver_tolerance_x_m &&
               std::abs(position_error.y) <= config.deliver_tolerance_y_m &&
               std::abs(heading) <= config.deliver_heading_tolerance_rad &&
               speed < config.deliver_relative_speed_max_mps;
    }
} // namespace app
