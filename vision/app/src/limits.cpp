// 速度处理的纯计算，调用顺序见 main.cpp。
#include "limits.hpp"

#include <algorithm>
#include <cmath>

namespace app
{
    controller::Command smooth_follow(controller::Command command,
                                      const controller::Command &previous, double dt_s,
                                      double tau_s)
    {
        if (tau_s == 0.0)
            return command;

        const double alpha = dt_s / (tau_s + dt_s);
        return {{previous.velocity.x + alpha * (command.velocity.x - previous.velocity.x),
                 previous.velocity.y + alpha * (command.velocity.y - previous.velocity.y)},
                previous.angular_velocity + alpha * (command.angular_velocity - previous.angular_velocity)};
    }

    controller::Command LimitedCommand::scaled(double scale) const
    {
        return {{recovery.x + scale * motion.velocity.x, recovery.y + scale * motion.velocity.y},
                scale * motion.angular_velocity};
    }

    LimitedCommand limit_approach(controller::Command command,
                                  const std::optional<localization::State> &state,
                                  controller::Vec2 car_velocity, bool active_recovery,
                                  const AppConfig &config)
    {
        if (!state || config.min_distance_m <= 0.0)
            return {command, {}};

        const double nx = std::cos(state->heading);
        const double ny = std::sin(state->heading);
        const double approach = command.velocity.x * nx + command.velocity.y * ny;
        const double actual = car_velocity.x * nx + car_velocity.y * ny;
        double distance = state->lateral_distance;
        if (active_recovery)
        {
            // 命令取平滑后、限速前的值。命令已减速时仍考虑车体向前的惯性。
            distance -= std::max({approach, actual, 0.0}) * config.approach_lookahead_s;
        }
        if (distance >= config.min_distance_m)
            return {command, {}, ApproachInfo{distance, approach, actual, 0}};

        const double gain = active_recovery ? std::max(0.0, config.approach_recovery_gain) : 0.0;
        const double retreat = gain * (config.min_distance_m - distance);

        // 靠近为正。剩余运动只含切向、超出预留量的退速和角速度。
        const double remove = std::max(approach, -retreat);
        command.velocity.x -= remove * nx;
        command.velocity.y -= remove * ny;
        return {command, {-retreat * nx, -retreat * ny},
                ApproachInfo{distance, approach, actual, retreat}};
    }

    LimitedCommand limit_velocity(LimitedCommand command, const AppConfig &config)
    {
        // 从已占用的速度 base 出发，沿增量方向算到正界或负界的余量。
        const auto scale_for = [](double base, double delta, double limit)
        {
            if (delta == 0.0)
                return 1.0;
            const double room = delta > 0.0 ? limit - base : limit + base;
            return std::clamp(room / std::abs(delta), 0.0, 1.0);
        };
        auto &r = command.recovery;
        const double retreat = std::min(scale_for(0, r.x, config.max_vx_mps),
                                        scale_for(0, r.y, config.max_vy_mps));
        r.x *= retreat;
        r.y *= retreat;

        auto &v = command.motion.velocity;
        const double scale = std::min(scale_for(r.x, v.x, config.max_vx_mps),
                                      scale_for(r.y, v.y, config.max_vy_mps));
        v.x *= scale;
        v.y *= scale;
        command.motion.angular_velocity *= scale;
        return command;
    }

    double follow_scale(const LimitedCommand &command, adapter::Target target,
                        const controller::CurrentState &current, double dt_s,
                        const AppConfig &config)
    {
        const double left = config.follow_left_bearing_rad;
        const double right = config.follow_right_bearing_rad;
        if (left <= 0.0 || right <= 0.0 || !current.target_position ||
            (target == adapter::Target::Mark && !current.target_velocity))
            return 1.0;

        const auto &p = *current.target_position;
        const double r2 = p.x * p.x + p.y * p.y;
        if (r2 == 0.0)
            return 1.0;

        // MARK 表观速度补偿实际车速，目标运动项不随候选车速缩放。TAG 按静止处理。
        double target_rate = 0.0;
        if (target == adapter::Target::Mark)
        {
            const auto &u = *current.target_velocity;
            const double wx = u.x + current.car_velocity.x - current.car_angular_velocity * p.y;
            const double wy = u.y + current.car_velocity.y + current.car_angular_velocity * p.x;
            target_rate = (p.x * wy - p.y * wx) / r2;
        }
        // 固定退速和目标运动计入 A，只有剩余运动产生的方位变化 D 随系数缩放。
        const auto rate = [&](const controller::Vec2 &v) { return (p.y * v.x - p.x * v.y) / r2; };
        const double t = config.bearing_lookahead_s > 0.0 ? config.bearing_lookahead_s : dt_s;
        const double a = std::atan2(p.y, p.x) + t * (target_rate + rate(command.recovery));
        const double d = t * (rate(command.motion.velocity) - command.motion.angular_velocity);

        // 满速越界时取最靠近满速的可行点，整段越界时取最近端点。
        const double end = a + d;
        const double bound = std::clamp(end, -right, left);
        return d == 0.0 || end == bound ? 1.0 : std::clamp((bound - a) / d, 0.0, 1.0);
    }
} // namespace app
