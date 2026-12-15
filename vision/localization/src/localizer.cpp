// Localizer 实现：量测覆盖纠正，闭式圆弧积分推算。接口见 include/localization/localizer.hpp。
#include "localization/localizer.hpp"

#include <cmath>

namespace localization
{
    namespace
    {
        // 把角度归一化到 [-π, π]。
        double wrap_angle(double angle)
        {
            while (angle > M_PI)
            {
                angle -= 2.0 * M_PI;
            }
            while (angle < -M_PI)
            {
                angle += 2.0 * M_PI;
            }
            return angle;
        }
    }  // namespace

    void Localizer::set(const State &state)
    {
        state_ = state;
    }

    void Localizer::update(double vx, double vy, double omega, double dt)
    {
        if (!state_.has_value() || dt <= 0.0)
        {
            return;
        }

        const double theta = state_->heading;
        // 车左转（omega 为正）时，固定法线在车体系的方位角减小。
        const double theta_next = theta - omega * dt;

        // d 的变化率 -(vx·cosθ + vy·sinθ) 随 θ 转动，对时间闭式积分。
        double delta_distance = 0.0;
        if (std::abs(omega) < 1e-9)
        {
            // 不转弯：走直线公式
            // omega 接近 0 时闭式公式除零，退化为直线公式。
            delta_distance = -(vx * std::cos(theta) + vy * std::sin(theta)) * dt;
        }
        else
        {
            // 在转弯：走闭式公式
            delta_distance = vx * (std::sin(theta_next) - std::sin(theta)) / omega -
                             vy * (std::cos(theta_next) - std::cos(theta)) / omega;
        }

        state_->heading = wrap_angle(theta_next);
        state_->lateral_distance += delta_distance;
    }

    std::optional<State> Localizer::state() const
    {
        return state_;
    }

    void Localizer::reset()
    {
        state_.reset();
    }
}  // namespace localization
