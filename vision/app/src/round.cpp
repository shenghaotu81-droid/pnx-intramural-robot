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
        {
            round.enter(Stage::ExitSearchTag, now);
            round.scan_direction = 1.0; // 已向右横移一段，进全区后先左转
        }
        else if ((round.stage == Stage::ExitFollowTag || round.stage == Stage::ExitAlignTag) &&
                 actions.freshness(adapter::Target::Tag) > config.tag_freshness_timeout_s)
            round.enter(Stage::ExitSearchTag, now);
    }

    void record_side(Round &round, bool measured, const controller::CurrentState &current,
                     const AppConfig &config)
    {
        const bool mark = round.stage == Stage::FollowMark ||
                          (round.stage == Stage::EnterSearchMark && !round.sweep_start);
        const bool tag = round.stage == Stage::ExitFollowTag || round.stage == Stage::ExitAlignTag;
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
            if (round.scan_direction == 0.0)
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

    namespace
    {
        controller::Vec2 rotate(controller::Vec2 v, double angle)
        {
            const double c = std::cos(angle), s = std::sin(angle);
            return {c * v.x - s * v.y, s * v.x + c * v.y};
        }
    } // namespace

    void Odometry::update(controller::Vec2 velocity, double omega, double dt)
    {
        // 与定位库相同，长时间断帧最多推算 0.2 s。
        dt = std::clamp(dt, 0.0, 0.2);
        const auto dp = rotate(velocity, yaw + 0.5 * omega * dt);
        position.x += dp.x * dt;
        position.y += dp.y * dt;
        yaw = controller::wrap_angle(yaw + omega * dt);
    }

    controller::Vec2 Odometry::world_point(controller::Vec2 p) const
    {
        const auto v = rotate(p, yaw);
        return {position.x + v.x, position.y + v.y};
    }

    controller::Vec2 Odometry::body_point(controller::Vec2 p) const
    {
        return rotate({p.x - position.x, p.y - position.y}, -yaw);
    }

    bool is_mark_search(Stage stage)
    {
        return stage == Stage::SearchMark || stage == Stage::RealignMark ||
               stage == Stage::LateralSearchMark;
    }

    double hold_heading(const controller::Controller &controller, double yaw, double goal)
    {
        controller::DesiredState desired{};
        desired.target_heading = 0;
        // 控制器用车体系目标角，固定坐标的保持角先减当前车头角。
        return controller.compute({}, desired, controller::wrap_angle(goal - yaw)).angular_velocity;
    }

    controller::Command search_mark(Round &round, std::optional<double> theta, Clock::time_point now,
                                    const AppConfig &config, const controller::Controller &controller)
    {
        if (!round.mark_search)
        {
            const double side = round.edge_side != 0 ? round.edge_side :
                                round.last_side > 0 ? 1.0 : -1.0;
            // 首拍有定位则取 MARK 法向，无锚点取进场车头方向。摆扫中新量测不改参考。
            const double center = theta ? controller::wrap_angle(round.odom.yaw + *theta) : 0.0;
            round.mark_search = MarkSearch{center, side, round.odom.yaw};
        }

        auto &s = *round.mark_search;
        const double speed = std::abs(config.search_angular_velocity_radps);
        if (round.stage != Stage::LateralSearchMark)
        {
            const bool outbound = round.stage == Stage::SearchMark;
            round.zone = SearchZone::Half;
            const double goal = outbound ?
                s.heading + s.side * std::max(0.0, config.mark_search_sweep_rad) : s.heading;
            const double error = controller::wrap_angle(goal - round.odom.yaw);
            constexpr double align_tolerance = 0.05;
            const bool reached = std::abs(error) <= align_tolerance;
            // 反馈有转动才算到界。留两秒给起步，堵转也会结束本段。
            const double angle = std::abs(controller::wrap_angle(goal - s.turn_start));
            if (!reached && speed > 0 && now - round.entered < Seconds(angle / speed + 2))
                return {{}, std::copysign(speed, error)};

            if (outbound)
            {
                s.turn_start = round.odom.yaw;
                round.enter(Stage::RealignMark, now, round.edge_side);
            }
            else if (reached)
            {
                s.origin = round.odom.position;
                round.enter(Stage::LateralSearchMark, now, round.edge_side);
            }
            else
                round.enter(Stage::ExitLateralTag, now);
            return {};
        }

        round.zone = SearchZone::Lateral;
        const double distance = config.mark_search_distance_m;
        const double lateral_speed = std::min(config.mark_search_speed_mps, config.max_vy_mps);
        const auto offset = rotate({round.odom.position.x - s.origin.x,
                                    round.odom.position.y - s.origin.y}, -s.heading);
        const double progress = s.side * offset.y;
        // 按实际位移换向。单程超出两倍名义用时视为未能完成，避免被挡后一直横推。
        if (distance <= 0 || lateral_speed <= 0 ||
            (s.returning && progress <= 0) ||
            (s.returning && now - round.entered >= Seconds(2 * distance / lateral_speed)))
        {
            round.enter(Stage::ExitLateralTag, now);
            return {};
        }
        if (!s.returning && (progress >= distance ||
            now - round.entered >= Seconds(2 * distance / lateral_speed)))
        {
            s.returning = true;
            round.entered = now;
        }
        const double vy = (s.returning ? -s.side : s.side) * lateral_speed;
        return {{0, vy}, hold_heading(controller, round.odom.yaw, s.heading)};
    }

    controller::Command rfid_command(Round &round, controller::Vec2 center, Clock::time_point now,
                                     const AppConfig &config, const controller::Controller &controller,
                                     controller::CurrentState &current,
                                     controller::DesiredState &desired)
    {
        // 先到读卡中心，随后前后各过一次端点回中心，再左右过端点回中心。
        const controller::Vec2 offsets[] = {{}, {}, {config.rfid_retry_x_m, 0},
            {-config.rfid_retry_x_m, 0}, {}, {0, config.rfid_retry_y_m},
            {0, -config.rfid_retry_y_m}, {}};
        const auto leg = round.rfid_leg;
        const auto offset = offsets[static_cast<int>(leg)];
        const controller::Vec2 goal{center.x + offset.x, center.y + offset.y};
        desired.target_position = goal;
        desired.target_heading = 0.0;
        current.target_position = round.tag_point ?
            std::optional<controller::Vec2>(round.odom.body_point(*round.tag_point)) : std::nullopt;
        const double heading = controller::wrap_angle(round.held_yaw - round.odom.yaw);
        auto command = controller.compute(current, desired, heading);
        auto &p = current.target_position;
        // 到位口径比接近 TAG 更窄，保证停车点靠近 RFID 实测中心。
        constexpr double rfid_tolerance = 0.02;
        const bool reached = p && std::abs(p->x - goal.x) <= rfid_tolerance &&
                             std::abs(p->y - goal.y) <= rfid_tolerance;

        if (leg == RfidLeg::Wait)
        {
            command.velocity = {};
            if (!reached)
                round.rfid_leg = RfidLeg::Approach;
            else if (now - round.rfid_wait >= Seconds(0.5))
                round.rfid_leg = RfidLeg::Back;
        }
        else if (reached)
        {
            command.velocity = {};
            if (leg == RfidLeg::Approach)
            {
                round.rfid_leg = RfidLeg::Wait;
                round.rfid_wait = now;
            }
            else
                round.rfid_leg = leg == RfidLeg::LatCenter ? RfidLeg::Back
                    : static_cast<RfidLeg>(static_cast<int>(leg) + 1);
        }
        return command;
    }

    void confirm_stage(Round &round, bool measured, bool aligned, bool edge_stop,
                       const DeliverWindow &window, const controller::CurrentState &current,
                       Clock::time_point now, const AppConfig &config,
                       const adapter::AdapterConfig &adapter)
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
        case Stage::RealignMark:
        case Stage::LateralSearchMark:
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
        case Stage::EnterDriveMark:
        case Stage::Backup:
            break;
        }
    }
} // namespace app
