// 正式主程序的阶段转移和扫描方向。
#include "round.hpp"

#include "deliver_window.hpp"

#include <cmath>

namespace app
{
    // 动作选择。丢检和横移超时当帧生效，不等下一次 tick。
    void check_timeout(Round &round, const StateMachine &actions, Clock::time_point now,
                       const AppConfig &config)
    {
        if (round.stage == Stage::FollowMark &&
            actions.freshness(adapter::Target::Mark) >= config.mark_freshness_timeout_s)
            round.enter(Stage::SearchMark, now);
        else if (round.stage == Stage::ExitLateralTag &&
                 now - round.entered >= Seconds(config.exit_search_timeout_s))
            round.enter(Stage::ExitSearchTag, now);
        else if ((round.stage == Stage::ExitFollowTag || round.stage == Stage::ExitAlignTag) &&
                 actions.freshness(adapter::Target::Tag) > config.tag_freshness_timeout_s)
            round.enter(Stage::ExitSearchTag, now);
    }

    double scan_omega(Round &round, double omega, std::optional<double> heading,
                      Clock::time_point now, const AppConfig &config,
                      const ActionsConfig &actions)
    {
        const auto remember = [&](double speed)
        {
            round.scan_direction = speed == 0.0 ? 0.0 : std::copysign(1.0, speed);
            return speed;
        };
        if (!heading)
        {
            // 未锚定时先扫 T 秒，之后每 2T 秒反向。卡边起转沿目标所在侧。
            const double t = config.scan_flip_interval_s;
            const double elapsed = Seconds(now - round.entered).count();
            const double start = round.edge_side != 0.0
                ? std::copysign(std::abs(omega), round.edge_side)
                : omega;
            const bool reverse = t > 0.0 && std::fmod(elapsed + t, 4.0 * t) >= 2.0 * t;
            return remember(reverse ? -start : start);
        }

        if (!round.sweep_start)
            round.sweep_start = now;
        const bool fallback = now - *round.sweep_start >= Seconds(config.search_rotate_timeout_s);
        if (!fallback && round.edge_side == 0.0)
            return remember(omega);

        // 左转时 θ 减小。界内延续上一拍方向，到界或越界时转回界内。
        const double lo = fallback ? config.fallback_scan_min_heading_rad
                                   : actions.search_rotate_min_heading;
        const double hi = fallback ? config.fallback_scan_max_heading_rad
                                   : actions.search_rotate_max_heading;
        const double speed = std::abs(fallback ? config.fallback_scan_angular_velocity_radps : omega);
        if (*heading <= lo)
            return remember(-speed);
        if (*heading >= hi)
            return remember(speed);
        const double direction = round.scan_direction != 0.0 ? round.scan_direction : omega;
        return remember(std::copysign(speed, direction));
    }

    bool mark_in_place(const controller::CurrentState &current, const AppConfig &config,
                       const adapter::AdapterConfig &adapter)
    {
        if (!current.target_position || !current.target_heading)
            return false;

        const auto &p = *current.target_position;
        const auto &goal = adapter.follow_target_position;
        return in_deliver_window({p.x - goal.x, p.y - goal.y},
                                 *current.target_heading - adapter.follow_target_heading,
                                 current.target_velocity, true, config);
    }

    void confirm_stage(Round &round, bool measured, bool aligned, bool edge_stop,
                       const controller::CurrentState &current, Clock::time_point now,
                       const AppConfig &config, const adapter::AdapterConfig &adapter)
    {
        const auto confirm = [&](bool reached, Stage next, double edge = 0.0)
        {
            round.settled = reached ? round.settled + 1 : 0;
            if (reached && round.settled >= config.settle_frames)
                round.enter(next, now, edge);
        };
        const auto &p = current.target_position;
        const auto bearing = [&]() { return std::atan2(p->y, p->x); };
        const auto confirm_edge = [&](Stage search, bool in_place)
        {
            const double phi = edge_stop ? bearing() : 0.0;
            const bool blocked = edge_stop && !in_place &&
                (phi >= config.follow_left_bearing_rad || phi <= -config.follow_right_bearing_rad);
            if (round.counting_edge != blocked)
                round.settled = 0;
            round.counting_edge = blocked;
            if (blocked)
                confirm(true, search, std::copysign(1.0, phi));
            return blocked;
        };
        const auto reacquired = [&]()
        {
            if (!measured || round.edge_side == 0.0)
                return measured;
            if (!p || (p->x == 0.0 && p->y == 0.0))
                return false;
            const double phi = bearing();
            return phi > -config.follow_right_bearing_rad && phi < config.follow_left_bearing_rad;
        };

        switch (round.stage)
        {
        case Stage::EnterSearchMark:
        case Stage::SearchMark:
            confirm(reacquired(), Stage::FollowMark);
            break;
        case Stage::FollowMark:
            if (!confirm_edge(Stage::SearchMark, edge_stop && mark_in_place(current, config, adapter)))
                round.settled = 0;
            break;
        case Stage::ExitAlignMark:
            confirm(aligned, Stage::ExitLateralTag);
            break;
        case Stage::ExitLateralTag:
        case Stage::ExitSearchTag:
            confirm(reacquired(), Stage::ExitFollowTag);
            break;
        case Stage::ExitFollowTag:
        case Stage::ExitAlignTag:
        {
            // 对正时车体系位置可能变化，进 Backup 前复核。
            const auto &goal = adapter.approach_target_position;
            const bool in_place = p && std::abs(p->x - goal.x) <= config.exit_tolerance_x_m &&
                                  std::abs(p->y - goal.y) <= config.exit_tolerance_y_m;
            if (round.stage == Stage::ExitFollowTag)
            {
                if (!confirm_edge(Stage::ExitSearchTag, in_place))
                    confirm(in_place, Stage::ExitAlignTag);
            }
            else if (measured && !in_place)
                round.enter(Stage::ExitFollowTag, now);
            else
                confirm(in_place && aligned, Stage::Backup);
            break;
        }
        case Stage::Backup:
            break;
        }
    }
} // namespace app
