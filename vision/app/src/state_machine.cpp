// StateMachine 实现，接口见 include/state_machine.hpp。
#include "state_machine.hpp"

#include "actions.hpp"

#include <algorithm>
#include <cmath>

namespace app
{
    namespace
    {
        // 两个搜索动作共用 adapter 的 Search，只有转动搜索取扫描角速度。
        adapter::Mode mode_for(Action action)
        {
            if (action == Action::Follow)
                return adapter::Mode::Follow;
            if (action == Action::Align)
                return adapter::Mode::Align;
            if (action == Action::Backup)
                return adapter::Mode::Backup;
            return adapter::Mode::Search;
        }
    } // namespace

    StateMachine::StateMachine(const ActionsConfig &config,
                               const adapter::AdapterConfig &adapter_config,
                               const controller::ControllerConfig &controller_config)
        : config_(config), adapter_(adapter_config), controller_(controller_config)
    {
    }

    void StateMachine::update(const Input &input)
    {
        input_ = input;
        // 空时戳、重复帧和旧帧都不推进检出时刻。未选中的目标也独立计时。
        mark_history_.last_detection_us =
            std::max(mark_history_.last_detection_us, input.mark.stamp_us);
        tag_history_.last_detection_us =
            std::max(tag_history_.last_detection_us, input.tag.stamp_us);
    }

    void StateMachine::set_search_lateral_velocity(double velocity)
    {
        config_.search_lateral_velocity = velocity;
    }

    void StateMachine::update_localization(adapter::Target target,
                                           const controller::CurrentState &current,
                                           std::optional<std::int64_t> stamp_us)
    {
        info_.yaw = current.target_heading;
        info_.yaw_result = current.target_heading ? YawResult::Skipped : YawResult::Missing;

        // 换参照线时保留 θ，旧 d 不能用于新目标调距。缺测和换目标都打断重捕。
        const bool switched = last_target_ && *last_target_ != target;
        if (switched)
            info_.distance_valid = false;
        last_target_ = target;
        if (switched || !stamp_us)
            controller_.update_yaw(std::nullopt);

        // 相邻 tick 的时间差只用于积分。首帧取零，长间隔最多推算 0.2 s。
        const auto now = input_.now_us;
        const double dt = std::clamp((now - previous_us_.value_or(now)) * 1e-6, 0.0, 0.2);
        previous_us_ = now;

        // 重复量测不动重捕窗口。共用滤波器只接收晚于最后采纳时刻的量测。
        auto &history = target == adapter::Target::Mark ? mark_history_ : tag_history_;
        if (stamp_us && stamp_us == history.last_detection_us &&
            stamp_us > history.last_processed_us && stamp_us > controller_.last_accepted_yaw_us())
        {
            history.last_processed_us = stamp_us;
            const double theta = controller_.update_yaw(current.target_heading, stamp_us);
            const bool accepted = controller_.last_accepted_yaw_us() == stamp_us;
            if (current.target_heading)
                info_.yaw_result = accepted ? YawResult::Accepted : YawResult::Rejected;
            if (current.target_position && accepted)
            {
                // 只用同帧位置和已采纳的平滑 yaw，沿参照线法向投影求 d。
                const auto &p = *current.target_position;
                localizer_.set({theta, p.x * std::cos(theta) + p.y * std::sin(theta)});
                info_.distance_valid = true;
                return;
            }
        }

        localizer_.update(current.car_velocity.x, current.car_velocity.y,
                          current.car_angular_velocity, dt);
    }

    controller::Command StateMachine::tick(Action action, adapter::Target target,
                                           std::optional<controller::Vec2> tag_follow_position)
    {
        const auto &obs = target == adapter::Target::Mark ? input_.mark : input_.tag;
        auto adapted = adapter_.adapt({target, obs.position_camera, obs.velocity_camera, obs.rvec,
                                      input_.car_velocity, input_.car_angular_velocity, mode_for(action)});
        if (action == Action::Follow && target == adapter::Target::Tag && tag_follow_position)
            adapted.desired.target_position = tag_follow_position;
        update_localization(target, adapted.current, obs.stamp_us);

        const auto pose = localizer_.state();
        std::optional<double> heading;
        if (pose)
            heading = pose->heading;

        // 离开平移搜索就释放保持角，下次进入时按当帧 θ 重新取值。
        if (action != Action::SearchLateral)
            held_heading_.reset();

        info_.desired = adapted.desired;
        switch (action)
        {
        case Action::Follow:
            last_command_ = follow(controller_, adapted, heading);
            break;
        case Action::SearchRotate:
            // 搜索范围、扫向和计时由主程序处理。
            last_command_ = {{}, *adapted.desired.angular_velocity};
            break;
        case Action::SearchLateral:
            last_command_ = search_lateral(controller_, config_, heading, held_heading_);
            info_.desired.target_heading = held_heading_;
            break;
        case Action::Align:
            last_command_ = align(controller_, adapted.desired, heading, config_.heading_deadband);
            break;
        case Action::Backup:
            last_command_ = backup(controller_, adapted.desired,
                                   info_.distance_valid ? pose : std::nullopt, config_.heading_deadband);
            break;
        default:
            last_command_ = {};
            break;
        }
        return last_command_;
    }

    void StateMachine::reset()
    {
        controller_.reset();
        localizer_.reset();
        input_ = {};
        mark_history_ = {};
        tag_history_ = {};
        previous_us_.reset();
        last_target_.reset();
        info_ = {};
        held_heading_.reset();
        last_command_ = {};
    }

    std::optional<localization::State> StateMachine::state() const
    {
        return localizer_.state();
    }

    std::optional<double> StateMachine::freshness(adapter::Target target) const
    {
        const auto &history = target == adapter::Target::Mark ? mark_history_ : tag_history_;
        if (!history.last_detection_us)
            return std::nullopt;
        return (input_.now_us - *history.last_detection_us) * 1e-6;
    }

    std::optional<controller::Vec2> StateMachine::target_position(adapter::Target target) const
    {
        // 显示查询只转换所需的量，不重复解算姿态或更新滤波器。
        const auto &obs = target == adapter::Target::Mark ? input_.mark : input_.tag;
        adapter::AdapterInput input{};
        input.target = target;
        input.position_camera = obs.position_camera;
        return adapter_.adapt(input).current.target_position;
    }

    std::optional<controller::Vec2> StateMachine::target_velocity(adapter::Target target) const
    {
        const auto &obs = target == adapter::Target::Mark ? input_.mark : input_.tag;
        adapter::AdapterInput input{};
        input.target = target;
        input.velocity_camera = obs.velocity_camera;
        return adapter_.adapt(input).current.target_velocity;
    }
} // namespace app
