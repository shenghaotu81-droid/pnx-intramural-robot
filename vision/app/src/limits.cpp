// Follow 航向限幅和分轴线速度限速，接口见 include/limits.hpp。
#include "limits.hpp"

#include <algorithm>
#include <cmath>

namespace app
{
    double limit_follow_omega(double omega, adapter::Target target,
                              const controller::CurrentState &current, double dt_s,
                              const AppConfig &config)
    {
        const double limit = config.omega_limit_bearing_rad;
        if (limit <= 0.0 || !current.target_position)
            return omega;

        const auto &p = *current.target_position;
        const double r2 = p.x * p.x + p.y * p.y;
        if (r2 == 0.0)
            return omega;

        // b 是相对平移引起的方位变化率。静止 TAG 用车速反推，MARK 未测速时只考虑转动。
        double b = 0.0;
        if (target == adapter::Target::Tag)
        {
            const auto &v = current.car_velocity;
            b = (p.y * v.x - p.x * v.y) / r2;
        }
        else if (current.target_velocity)
        {
            // MARK 表观速度已含自车转动，加回当前车角速度。
            const auto &u = *current.target_velocity;
            b = (p.x * u.y - p.y * u.x) / r2 + current.car_angular_velocity;
        }

        // 下一帧方位约为 φ + (b - ω) · dt。把区间扩到包含零，只减速，不反转。
        const double phi = std::atan2(p.y, p.x);
        const double dt = dt_s > 0.0 ? dt_s : 1.0 / 23.0;
        const double lo = b - (limit - phi) / dt;
        const double hi = b + (limit + phi) / dt;
        return std::clamp(omega, std::min(lo, 0.0), std::max(hi, 0.0));
    }

    controller::Vec2 limit_velocity(controller::Vec2 velocity, const AppConfig &config)
    {
        return {std::clamp(velocity.x, -config.max_vx_mps, config.max_vx_mps),
                std::clamp(velocity.y, -config.max_vy_mps, config.max_vy_mps)};
    }
} // namespace app
