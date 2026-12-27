// 正式主程序的阶段转移和扫描方向。
#include "round.hpp"

#include "controller/yaw_filter.hpp"

#include <algorithm>
#include <cmath>

namespace app
{
    // 动作选择。丢检和横移超时当帧生效，不等下一次 tick。
    void start_round(Round &round, Clock::time_point now, const AppConfig &config)
    {
        round = {};
        const bool drive = config.enter_drive_speed_mps > 0 && config.enter_drive_time_s > 0;
        round.enter(drive ? Stage::EnterDriveMark : Stage::EnterSearchMark, now);
    }

    Clock::time_point enter_drive_deadline(const Round &round, const AppConfig &config)
    {
        return round.entered + std::chrono::duration_cast<Clock::duration>(
            Seconds(config.enter_drive_time_s));
    }

    void finish_enter_drive(Round &round, Clock::time_point now, const AppConfig &config)
    {
        if (round.stage == Stage::EnterDriveMark && now >= enter_drive_deadline(round, config))
            round.enter(Stage::EnterSearchMark, now);
    }

    void check_timeout(Round &round, const StateMachine &actions, Clock::time_point now,
                       const AppConfig &config)
    {
        if (round.stage == Stage::FollowMark &&
            actions.freshness(adapter::Target::Mark) >= config.mark_freshness_timeout_s)
            round.enter(Stage::SearchMark, now);
        else if (round.stage == Stage::ExitLateralTag &&
                 now - round.entered >= Seconds(config.exit_search_timeout_s))
            round.enter(Stage::ExitSearchTag, now);
        else if (round.stage == Stage::ExitFollowTag &&
                 actions.freshness(adapter::Target::Tag) > config.tag_freshness_timeout_s)
            round.enter(Stage::ExitSearchTag, now);
    }

    void record_side(Round &round, bool measured, const controller::CurrentState &current,
                     const AppConfig &config)
    {
        const bool mark = round.stage == Stage::FollowMark ||
                          (round.stage == Stage::EnterSearchMark && !round.sweep_start);
        const bool tag = round.stage == Stage::ExitFollowTag;
        if (!measured || (!mark && !tag) || !current.target_position)
            return;

        // 左右方位界各取一半。中心区只有 MARK 用表观横速更新侧别。
        const auto &p = *current.target_position;
        const double phi = std::atan2(p.y, p.x);
        if (phi > 0.5 * config.follow_left_bearing_rad)
            round.last_side = 1.0;
        else if (phi < -0.5 * config.follow_right_bearing_rad)
            round.last_side = -1.0;
        else if (mark && current.target_velocity && current.target_velocity->y != 0.0)
            round.last_side = std::copysign(1.0, current.target_velocity->y);
    }

    double scan_omega(Round &round, double opening_omega, std::optional<double> heading,
                      Clock::time_point now, const AppConfig &config)
    {
        if (round.stage == Stage::EnterSearchMark && !heading)
        {
            round.zone = SearchZone::Opening;
            // 开局先扫 T 秒，之后每 2T 秒反向。
            const double t = config.scan_flip_interval_s;
            const double elapsed = Seconds(now - round.entered).count();
            const bool reverse = t > 0.0 && std::fmod(elapsed + t, 4.0 * t) >= 2.0 * t;
            return reverse ? -opening_omega : opening_omega;
        }

        const double speed = std::abs(config.search_angular_velocity_radps);
        if (!round.sweep_start)
        {
            round.sweep_start = now;
            round.scan_direction = round.last_side > 0.0 ? 1.0 : -1.0;
        }
        else if (!heading)
        {
            // 无锚点时只累计上一拍转速有效的时间，命令过期后的停车不计转角。
            const auto lifetime = std::chrono::duration_cast<Clock::duration>(
                Seconds(config.camera_failure_timeout_s));
            const auto dt = std::min(now - round.scan_at, lifetime);
            if (round.scan_direction != 0.0)
                round.scan_time += round.scan_direction > 0.0 ? -dt : dt;
        }
        round.scan_at = now;

        // 半区以 0 为内界。超时后放开内界，延续上一拍扫向。
        const bool half = round.last_side != 0.0 &&
                          now - *round.sweep_start < Seconds(config.search_half_zone_timeout_s);
        round.zone = half ? SearchZone::Half : SearchZone::Full;
        const double lo = half && round.last_side < 0.0 ? 0.0 : config.search_left_heading_rad;
        const double hi = half && round.last_side > 0.0 ? 0.0 : config.search_right_heading_rad;
        const double theta = heading.value_or(Seconds(round.scan_time).count() * speed);

        // 左转时 θ 减小。到界或在界外时先转回区内。
        if (lo == hi && theta == lo)
            round.scan_direction = 0.0;
        else if (theta <= lo)
            round.scan_direction = -1.0;
        else if (theta >= hi)
            round.scan_direction = 1.0;
        return round.scan_direction * speed;
    }

    bool mark_search_expired(const Round &round, Clock::time_point now, const AppConfig &config)
    {
        return round.stage == Stage::SearchMark &&
               now - round.sweep_start.value_or(round.entered) >= Seconds(config.search_half_zone_timeout_s);
    }

    const char *rfid_leg_name(RfidLeg leg)
    {
        static constexpr const char *names[]{
            "Center", "Wait", "Back", "Forward", "LongCenter", "Right", "Left", "LateralCenter"};
        return names[static_cast<int>(leg)];
    }

    controller::Vec2 rfid_goal(RfidLeg leg, controller::Vec2 center, const AppConfig &config)
    {
        // TAG 车体系 x 随后退增大，y 随右移增大。
        switch (leg)
        {
        case RfidLeg::Back:    center.x += config.rfid_retry_x_m; break;
        case RfidLeg::Forward: center.x -= config.rfid_retry_x_m; break;
        case RfidLeg::Right:   center.y += config.rfid_retry_y_m; break;
        case RfidLeg::Left:    center.y -= config.rfid_retry_y_m; break;
        default: break;
        }
        return center;
    }

    bool rfid_aligned(const controller::CurrentState &current,
                      const controller::DesiredState &desired, const AppConfig &config)
    {
        const auto &p = current.target_position;
        const auto &g = desired.target_position;
        return p && g && current.target_heading && desired.target_heading &&
               std::abs(p->x - g->x) <= config.exit_tolerance_x_m &&
               std::abs(p->y - g->y) <= config.exit_tolerance_y_m &&
               std::abs(controller::wrap_angle(*current.target_heading - *desired.target_heading)) <=
                   config.exit_heading_tolerance_rad;
    }

    void confirm_stage(Round &round, bool measured, bool aligned, bool edge_stop,
                       const DeliverWindow &window, const controller::CurrentState &current,
                       Clock::time_point now, const AppConfig &config,
                       bool rfid_ready)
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
            if (!confirm_edge(Stage::SearchMark, window.in_place()))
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
            if (confirm_edge(Stage::ExitSearchTag, rfid_ready))
                break;
            if (!rfid_ready)
            {
                round.settled = 0;
                if (round.rfid_leg == RfidLeg::Wait)
                    round.rfid_leg = RfidLeg::Center;
            }
            else if (round.rfid_leg == RfidLeg::Wait)
            {
                if (now - round.rfid_wait >= Seconds(config.rfid_wait_s))
                    round.rfid_leg = RfidLeg::Back;
            }
            else if (++round.settled >= config.settle_frames)
            {
                round.settled = 0;
                if (round.rfid_leg == RfidLeg::Center)
                {
                    round.rfid_leg = RfidLeg::Wait;
                    round.rfid_wait = now;
                }
                else
                    round.rfid_leg = round.rfid_leg == RfidLeg::LateralCenter ? RfidLeg::Back :
                        static_cast<RfidLeg>(static_cast<int>(round.rfid_leg) + 1);
            }
            break;
        case Stage::EnterDriveMark:
            break;
        }
    }
} // namespace app
