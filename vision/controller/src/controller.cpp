// 控制律实现（前馈 + 位置 P + 航向 P）
#include "controller/controller.hpp"

namespace controller
{
    Controller::Controller(const ControllerConfig &config)
        : config_(config), yaw_filter_(config.yaw_filter)
    {
    }

    // 动作：跟 MARK / 退 TAG 用期望位置（位置伺服），对准 MARK/TAG 用期望朝向（航向伺服），转着扫用期望角速度（直接输出）
    // 线速度是控制器算出来的输出（P + 前馈），调用方不在控制器指定
    Command Controller::update(const CurrentState &current, const DesiredState &desired,
                               std::optional<std::int64_t> heading_measurement_us)
    {
        const double yaw = update_yaw(current.target_heading, heading_measurement_us);
        return compute(current, desired, yaw);
    }

    double Controller::update_yaw(std::optional<double> raw_yaw,
                                  std::optional<std::int64_t> heading_measurement_us)
    {
        // 1. 有量测时滤 yaw，缺测时打断重捕窗口。
        if (raw_yaw)
            return yaw_filter_.update(*raw_yaw, heading_measurement_us);

        yaw_filter_.miss_measurement();
        return yaw_filter_.smoothed_yaw();
    }

    Command Controller::compute(const CurrentState &current, const DesiredState &desired,
                                double heading) const
    {
        // 2. 表观速度补偿自车转动和平移后，按车体系 x、y 分别乘前馈系数。TAG 没有表观速度，前馈为 0。
        Vec2 feedforward_velocity{0.0, 0.0};
        if (current.target_velocity.has_value() && current.target_position.has_value() && desired.target_position.has_value())
        {
            feedforward_velocity = current.target_velocity.value();
            // ω×p = ω·(-p.y, p.x)
            feedforward_velocity.x += current.car_angular_velocity * (-current.target_position->y);
            feedforward_velocity.y += current.car_angular_velocity * (current.target_position->x);
            feedforward_velocity.x += current.car_velocity.x;
            feedforward_velocity.y += current.car_velocity.y;
            feedforward_velocity.x *= config_.position.feedforward_gain_x;
            feedforward_velocity.y *= config_.position.feedforward_gain_y;
        }

        // 3. 位置 P + 前馈（期望位置和实测位置都有）。
        Vec2 position_error{0.0, 0.0};
        if (desired.target_position.has_value() && current.target_position.has_value())
        {
            position_error.x = desired.target_position->x - current.target_position->x;
            position_error.y = desired.target_position->y - current.target_position->y;
        }
        // 纵向和横向分别用各自的位置 P 增益，1/s。
        Vec2 position_p{0.0, 0.0};
        position_p.x = config_.position.gain_x * -position_error.x;
        position_p.y = config_.position.gain_y * -position_error.y;
        Vec2 total_command{0.0, 0.0};
        total_command.x = position_p.x + feedforward_velocity.x;
        total_command.y = position_p.y + feedforward_velocity.y;

        // 4. 有期望朝向时，用传入的当前朝向算航向 P。指定期望角速度时直接输出该值。
        double heading_error = 0.0;
        if (desired.target_heading.has_value())
        {
            heading_error = desired.target_heading.value() - heading;
            // 航向误差统一使用 [-π, π] 内的包角。
            heading_error = wrap_angle(heading_error);
        }
        double heading_p = config_.heading.gain * -heading_error;
        if (desired.angular_velocity.has_value()) // 覆盖
        {
            heading_p = desired.angular_velocity.value();
        }

        // 5. 组 Command 返回。
        return Command{total_command.x, total_command.y, heading_p};
    }

    std::optional<std::int64_t> Controller::last_accepted_yaw_us() const
    {
        return yaw_filter_.last_accepted_yaw_us();
    }

    double Controller::smoothed_yaw() const
    {
        return yaw_filter_.smoothed_yaw();
    }

    void Controller::reset()
    {
        yaw_filter_.reset();
    }

} // namespace controller
