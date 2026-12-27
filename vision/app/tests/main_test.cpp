// 正式主程序的配置、命令处理与阶段转移，使用给定帧时戳和车体系观测。
#include "../src/round.hpp"
#include "app_config_loader.hpp"
#include "deliver_window.hpp"
#include "limits.hpp"

#include <cmath>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

namespace
{
    using adapter::Target;
    using app::AppConfig;
    using controller::Command;
    using controller::Vec2;

    void check(bool ok, const char *message)
    {
        if (!ok)
            throw std::runtime_error(message);
    }

    bool near(double actual, double expected)
    {
        return std::abs(actual - expected) < 1e-9;
    }

    // 同一套检查分别读正式模板、完整覆盖和只关闭方位限幅的配置。
    void check_config(const std::string &path, const AppConfig &expected)
    {
        const auto actual = app::load_app_config(path);
        check(actual.display_enabled == expected.display_enabled &&
                  actual.log_enabled == expected.log_enabled &&
                  actual.settle_frames == expected.settle_frames &&
                  actual.deliver_settle_frames == expected.deliver_settle_frames,
              "display or confirmation frames mismatch");
        check(actual.enter_drive_speed_mps == expected.enter_drive_speed_mps &&
                  actual.enter_drive_time_s == expected.enter_drive_time_s,
              "entry drive config mismatch");
        check(actual.scan_flip_interval_s == expected.scan_flip_interval_s &&
                  actual.search_angular_velocity_radps == expected.search_angular_velocity_radps &&
                  actual.search_left_heading_rad == expected.search_left_heading_rad &&
                  actual.search_right_heading_rad == expected.search_right_heading_rad &&
                  actual.search_half_zone_timeout_s == expected.search_half_zone_timeout_s &&
                  actual.mark_search_sweep_rad == expected.mark_search_sweep_rad &&
                  actual.mark_search_distance_m == expected.mark_search_distance_m &&
                  actual.mark_search_speed_mps == expected.mark_search_speed_mps &&
                  actual.rfid_retry_x_m == expected.rfid_retry_x_m &&
                  actual.rfid_retry_y_m == expected.rfid_retry_y_m,
              "scan config mismatch");
        check(actual.camera_failure_timeout_s == expected.camera_failure_timeout_s &&
                  actual.mark_freshness_timeout_s == expected.mark_freshness_timeout_s &&
                  actual.tag_freshness_timeout_s == expected.tag_freshness_timeout_s,
              "camera or freshness timeout mismatch");
        check(actual.deliver_tolerance_x_m == expected.deliver_tolerance_x_m &&
                  actual.deliver_tolerance_y_m == expected.deliver_tolerance_y_m &&
                  actual.deliver_heading_tolerance_rad == expected.deliver_heading_tolerance_rad &&
                  actual.deliver_relative_speed_max_mps ==
                      expected.deliver_relative_speed_max_mps &&
                  actual.delivered_timeout_s == expected.delivered_timeout_s,
              "delivery config mismatch");
        check(actual.exit_search_timeout_s == expected.exit_search_timeout_s &&
                  actual.exit_tolerance_x_m == expected.exit_tolerance_x_m &&
                  actual.exit_tolerance_y_m == expected.exit_tolerance_y_m,
              "exit config mismatch");
        check(actual.speed_filter_tau_s == expected.speed_filter_tau_s &&
                  actual.min_distance_m == expected.min_distance_m &&
                  actual.approach_recovery_gain == expected.approach_recovery_gain &&
                  actual.approach_lookahead_s == expected.approach_lookahead_s &&
                  actual.bearing_lookahead_s == expected.bearing_lookahead_s &&
                  actual.follow_left_bearing_rad == expected.follow_left_bearing_rad &&
                  actual.follow_right_bearing_rad == expected.follow_right_bearing_rad &&
                  actual.max_vx_mps == expected.max_vx_mps &&
                  actual.max_vy_mps == expected.max_vy_mps,
              "speed limits mismatch");
    }

    void configuration()
    {
        check_config("../config/app.yaml", {});
        check_config("config/app_override.yaml", {false, true, 4, 7,                // 显示和连续确认
                                                  0.3, 0.7,                     // 进场直行
                                                  1.5, 0.8, 1.3, 0.25, 0.11, 0.12, // 开局、MARK 搜索和 RFID 重试
                                                  -0.35, -0.4, 0.65, 9.0,          // 旋转搜索
                                                  0.25,  1.75, 0.75,             // 无图与两路丢检
                                                  0.06,  0.02, 0.12,  0.09, 3.5, // 投放
                                                  5.5,   0.08, 0.05,             // 退出
                                                  0.12, 0.24, 0.0, 0.0,          // 平滑和近距保护
                                                  0.0, 0.35, 0.28, 0.3, 0.6});   // 方位和速度上限
        AppConfig disabled;
        disabled.follow_right_bearing_rad = 0;
        check_config("config/omega_off.yaml", disabled);

        try
        {
            app::load_app_config("config/missing.yaml");
        }
        catch (const std::runtime_error &error)
        {
            check(std::string(error.what()) == "APP_CONFIG_OPEN_FAILED:config/missing.yaml",
                  "missing file error mismatch");
            return;
        }
        throw std::runtime_error("missing file accepted");
    }

    void enter_drive()
    {
        using namespace std::chrono_literals;
        const app::Clock::time_point now{};
        const controller::Controller hold({});
        app::Odometry odom;
        odom.update({0.3, 0}, 0.5, 0.2);
        check(near(odom.yaw, 0.1) && near(app::hold_heading(hold, odom.yaw, 0), -0.3),
              "entry drive did not correct gyro yaw");
        app::Round round;
        AppConfig config;
        app::start_round(round, now, config);
        check(round.stage == app::Stage::EnterSearchMark, "default entry did not skip drive");
        config.enter_drive_speed_mps = 0.3;
        app::start_round(round, now, config);
        check(round.stage == app::Stage::EnterSearchMark, "zero drive time did not skip drive");

        config.enter_drive_time_s = 0.7;
        config.enter_drive_speed_mps = 0.0;
        app::start_round(round, now, config);
        check(round.stage == app::Stage::EnterSearchMark, "zero drive speed did not skip drive");

        config.enter_drive_speed_mps = 0.3;
        round.deliverable = true;
        app::start_round(round, now, config);
        check(round.stage == app::Stage::EnterDriveMark && !round.deliverable &&
                  app::enter_drive_deadline(round, config) == now + 700ms,
              "entry drive did not reset round or set deadline");
        app::finish_enter_drive(round, now + 699ms, config);
        check(round.stage == app::Stage::EnterDriveMark, "drive ended early");
        app::finish_enter_drive(round, now + 700ms, config);
        check(round.stage == app::Stage::EnterSearchMark && round.entered == now + 700ms,
              "scan did not start at drive completion");
        app::start_round(round, now + 3s, config);
        check(round.stage == app::Stage::EnterDriveMark &&
                  app::enter_drive_deadline(round, config) == now + 3700ms,
              "new round reused previous drive timer");
    }

    void mark_recovery()
    {
        using namespace std::chrono_literals;
        using app::Stage;
        const AppConfig config;
        const controller::Controller controller({});
        const app::Clock::time_point now{};
        for (double side : {-1.0, 1.0})
        {
            app::Round r;
            r.last_side = side;
            r.enter(Stage::SearchMark, now);
            const auto at = [&](auto elapsed, std::optional<double> theta = {})
            {
                return app::search_mark(r, theta, now + elapsed, config, controller);
            };
            check(at(0s, 0.0).angular_velocity == side * 0.2, "wrong MARK sweep side");
            r.odom.yaw = side;
            check(at(5s).angular_velocity == 0 && r.stage == Stage::RealignMark,
                  "sweep did not end after one outbound leg");
            check(at(5s).angular_velocity == -side * 0.2, "turn did not return to center");
            r.odom.yaw = 0;
            at(10s);
            check(r.stage == Stage::LateralSearchMark && at(10s).velocity.y == side * 0.3,
                  "MARK search did not start coverage");
            r.odom.position.y = side * 1.41;
            r.odom.yaw = 0.1;
            const auto held = at(14s);
            check(held.velocity.y == side * 0.3 && near(held.angular_velocity, -0.3),
                  "lateral motion did not hold heading");
            r.odom.position.y = side * 1.42;
            check(at(15s).velocity.y == -side * 0.3, "MARK coverage did not reverse");
            r.odom.position.y = 0;
            at(20s);
            check(r.stage == Stage::ExitLateralTag, "failed coverage did not proceed to TAG");
        }
        app::Round stalled;
        stalled.enter(Stage::SearchMark, now);
        app::search_mark(stalled, 0.0, now, config, controller);
        app::search_mark(stalled, 0.0, now + 8s, config, controller);
        check(stalled.stage == Stage::RealignMark, "blocked rotation did not end");
        app::search_mark(stalled, 0.0, now + 8s, config, controller);
        app::search_mark(stalled, 0.0, now + 18s, config, controller);
        app::search_mark(stalled, 0.0, now + 18s, config, controller);
        check(stalled.stage == Stage::ExitLateralTag, "blocked translation did not end");
    }

    void rfid_retry()
    {
        using namespace std::chrono_literals;
        using app::RfidLeg;
        const app::Clock::time_point now{};
        AppConfig config;
        config.rfid_retry_x_m = 0.13;
        config.rfid_retry_y_m = 0.16;
        controller::CurrentState current{};
        controller::DesiredState desired{};
        const controller::Controller controller({});
        app::Round r;
        r.enter(app::Stage::Backup, now);
        const Vec2 center{1.27, 0.09};
        const auto step = [&](auto elapsed)
        {
            return app::rfid_command(r, center, now + elapsed, config, controller,
                                     current, desired);
        };
        r.tag_point = Vec2{0.7, 0.02};
        const auto approach = step(0s);
        check(approach.velocity.x < 0 && approach.velocity.y < 0, "RFID did not position both axes");
        r.tag_point = center;
        step(1s);
        check(r.rfid_leg == RfidLeg::Wait && step(1499ms).velocity.x == 0,
              "RFID did not pause at center");
        step(1500ms);
        const Vec2 points[] = {{1.40, 0.09}, {1.14, 0.09}, {1.27, 0.09},
                               {1.27, 0.25}, {1.27, -0.07}, {1.27, 0.09}};
        for (std::size_t i = 0; i < 6; ++i)
        {
            step(2s);
            check(near(desired.target_position->x, points[i].x) &&
                  near(desired.target_position->y, points[i].y), "wrong RFID retry target");
            r.tag_point = points[i];
            step(2s);
        }
        check(r.rfid_leg == RfidLeg::Back, "RFID cycle did not repeat");

        // 缺测时用最近 TAG 锚点和车体积分；正向角偏差应主动右转。
        r.odom.update({-0.3, 0}, 0.5, 0.2);
        check(step(3s).angular_velocity < 0 && current.target_position->x > center.x,
              "RFID did not use odometry or hold heading");
    }

    void deliver_window()
    {
        // 目标设在原点，直接用位置和航向误差核对边界。
        const auto ready = [](Vec2 error, double heading, std::optional<Vec2> velocity,
                              bool deliverable, const AppConfig &config)
        {
            adapter::AdapterConfig goal;
            goal.follow_target_position = {};
            controller::CurrentState current{};
            current.target_position = error;
            current.target_heading = heading;
            current.target_velocity = velocity;
            app::Round round;
            round.deliverable = deliverable;
            return round.count_window(true, app::in_deliver_window(current, goal, config));
        };
        const AppConfig config;
        const Vec2 stopped{};
        const double turn = 2 * std::acos(-1.0);

        // 位置和航向的正负边界均可投。角差先包角，越界时单独检查每一项。
        for (double sign : {-1.0, 1.0})
        {
            check(
                ready({sign * 0.04, -sign * 0.03}, sign * 0.15, stopped, true, config),
                "position or heading boundary rejected");
            check(ready({}, sign * (turn - 0.1), stopped, true, config),
                  "wrapped heading rejected");
            check(!ready({sign * 0.041, 0}, 0, stopped, true, config),
                  "longitudinal error accepted");
            check(!ready({0, sign * 0.031}, 0, stopped, true, config),
                  "lateral error accepted");
            check(!ready({}, sign * 0.151, stopped, true, config),
                  "heading error accepted");
        }

        // 两轴都未超限时模长仍可能超限。缺速度与实测静止要分开。
        check(ready({}, 0, Vec2{0.06, -0.07}, true, config), "slow motion rejected");
        check(!ready({}, 0, Vec2{0.08, -0.08}, true, config), "fast motion accepted");
        check(!ready({}, 0, Vec2{-0.1, 0}, true, config), "speed boundary accepted");
        check(!ready({}, 0, std::nullopt, true, config), "missing velocity accepted");
        check(!ready({}, 0, stopped, false, config), "delivery without permission");

        // 缺速度和航向时仍保留两轴判定。等待、预测和不可投都清连续计数。
        controller::CurrentState current{};
        current.target_position = Vec2{0.5, 0.1};
        auto detail = app::in_deliver_window(current, {}, config);
        check(detail.x_ok == true && detail.y_ok == false && !detail.speed_ok &&
              !detail.heading_ok && !detail.in_place(), "window components not independent");
        current.target_position->y = 0;
        current.target_heading = 0;
        current.target_velocity = stopped;
        detail = app::in_deliver_window(current, {}, config);
        app::Round round;
        check(!round.count_window(true, detail) && detail.in_place(), "delivery flag bypassed");
        round.deliverable = true;
        check(round.count_window(true, detail) && round.window_frames == 1 &&
              !round.count_window(false, detail) && round.window_frames == 0, "coast counted");
        for (auto state : {app::DeliverState::WaitAck, app::DeliverState::WaitDelivered})
        {
            round.delivery = state;
            check(!round.count_window(true, detail) && round.window_frames == 0, "wait counted");
        }

        // 核对配置覆盖后的窗口，纵向放宽、横向收紧。
        const auto tuned = app::load_app_config("config/app_override.yaml");
        check(ready({0.05, 0}, 0, stopped, true, tuned), "custom x tolerance ignored");
        check(!ready({0, 0.025}, 0, stopped, true, tuned),
              "custom y tolerance ignored");
    }

    void velocity()
    {
        const AppConfig config;
        const Command raw{{0.3, 1.6}, 0.4};
        const auto capped = app::limit_velocity({raw, {}}, config).scaled(1);
        check(near(capped.velocity.x, 0.15) && near(capped.velocity.y, 0.8) &&
                  near(capped.angular_velocity, 0.2),
              "lateral limit did not scale all axes");
        const auto reverse = app::limit_velocity({{{-0.8, -0.6}, -0.4}, {}}, config).scaled(1);
        check(near(reverse.velocity.x, -0.4) && near(reverse.velocity.y, -0.3) &&
                  near(reverse.angular_velocity, -0.2),
              "longitudinal limit did not scale all axes");
        check(app::limit_velocity({{{}, -1.0}, {}}, config).scaled(1).angular_velocity == -1.0,
              "pure rotation scaled");

        // 换向经过零点，角速度与平移同步平滑。时间常数为零时原样通过。
        const Command previous{{0.2, -0.2}, -0.4};
        const auto smooth = app::smooth_follow({{0.4, 0.2}, 0.4}, previous, 0.1, 0.1);
        check(near(smooth.velocity.x, 0.3) && near(smooth.velocity.y, 0) &&
                  near(smooth.angular_velocity, 0), "wrong filter step");
        check(app::smooth_follow(raw, previous, 0.03, 0).velocity.y == 1.6,
              "filter did not pass through");

        // 先滤波再投影，历史中的前进分量也要清掉。增益为零时只禁止靠近。
        const localization::State near_line{0, 0.19};
        const auto project = [&](const std::optional<localization::State> &state, double distance)
        {
            auto limits = config;
            limits.min_distance_m = distance;
            return app::limit_approach(smooth, state, {}, false, limits).scaled(1);
        };
        check(project(near_line, 0.2).velocity.x == 0, "filter history escaped approach limit");
        check(project(localization::State{0, 0.2}, 0.2).velocity.x == smooth.velocity.x &&
              project(std::nullopt, 0.2).velocity.x == smooth.velocity.x &&
              project(localization::State{0, -0.1}, 0).velocity.x == smooth.velocity.x,
              "inapplicable projection changed command");
        const auto tangent = app::limit_approach({{0, 0.3}, 0.4}, near_line, {}, false, config).scaled(1);
        const auto retreat = app::limit_approach({{-0.1, 0.3}, 0.4}, near_line, {}, false, config).scaled(1);
        check(retreat.velocity.x == -0.1 && tangent.velocity.x == 0 && tangent.velocity.y == 0.3,
              "retreat or tangent motion changed");

        const localization::State oblique{-std::acos(-1.0) / 6, 0.19};
        const auto lateral = app::limit_approach({{0, -0.1}, 0.4}, oblique, {}, false, config).scaled(1);
        check(near(lateral.velocity.x, -0.025 * std::sqrt(3.0)) &&
                  near(lateral.velocity.y, -0.075) && lateral.angular_velocity == 0.4,
              "oblique lateral projection");
    }

    void approach_recovery()
    {
        using app::Stage;
        AppConfig config;
        config.min_distance_m = 0.22;
        config.approach_lookahead_s = 0.0; // 对照 1.0.5 的当前距离投影
        app::Round round;
        const auto limit = [&](Command command, double heading = 0.0)
        {
            return app::limit_approach(command, localization::State{heading, 0.20},
                                       {}, round.active_recovery(), config).scaled(1);
        };

        // 板端近距线以内 2 cm，法向速度上限为 −0.03 m/s。
        round.stage = Stage::FollowMark;
        for (double vx : {0.3, 0.0, -0.01})
        {
            const auto result = limit({{vx, 0.2}, 0.4});
            check(near(result.velocity.x, -0.03) && result.velocity.y == 0.2 &&
                      result.angular_velocity == 0.4, "wrong normal recovery");
        }
        check(limit({{-0.1, 0}, 0}).velocity.x == -0.1, "faster retreat was reduced");

        // 两种目标的跟随和 TAG 旋转重找可退让，缺位置时也可用已锚定的距离。
        for (Stage stage : {Stage::FollowMark, Stage::ExitFollowTag,
                            Stage::ExitSearchTag})
        {
            round.stage = stage;
            const auto scan = limit({{}, -0.5}, std::acos(-1.0) / 6);
            check(near(scan.velocity.x, -0.015 * std::sqrt(3.0)) &&
                      near(scan.velocity.y, -0.015) && scan.angular_velocity == -0.5,
                  "oblique recovery lost translation or rotation");
        }
        for (Stage stage : {Stage::EnterSearchMark, Stage::SearchMark, Stage::RealignMark,
                            Stage::LateralSearchMark, Stage::ExitAlignMark, Stage::ExitLateralTag,
                            Stage::ExitAlignTag, Stage::Backup})
        {
            round.stage = stage;
            check(limit({}).velocity.x == 0 && limit({{0.1, 0}, 0}).velocity.x == 0,
                  "unexpected recovery or approach outside follow and search");
        }
        round.stage = Stage::FollowMark;
        config.approach_recovery_gain = 2.0;
        check(near(limit({}).velocity.x, -0.04), "custom gain ignored on stopped command");
        config.approach_recovery_gain = 0;
        check(limit({}).velocity.x == 0 && limit({{0.1, 0}, 0}).velocity.x == 0,
              "zero gain did not restore approach-only limit");
        config.approach_recovery_gain = -1.0;
        check(limit({{0.1, 0}, 0}).velocity.x == 0, "negative gain allowed approach");
    }

    void approach_prediction()
    {
        using app::Stage;
        AppConfig config;
        config.min_distance_m = 0.22;
        app::Round round;
        const localization::State state{0, 0.27};
        const auto limit = [&](double command, double actual)
        {
            return app::limit_approach({{command, 0}, 0}, state, {actual, 0},
                                       round.active_recovery(), config).scaled(1).velocity.x;
        };

        // 0.27 m 处以 0.3 m/s 接近，预测到 0.21 m，退速为 0.015 m/s。
        for (Stage stage : {Stage::FollowMark, Stage::ExitFollowTag,
                            Stage::ExitSearchTag})
        {
            round.stage = stage;
            check(near(limit(0.3, 0.1), -0.015) && near(limit(0.0, 0.3), -0.015) &&
                  near(limit(0.3, 0.4), -0.045) && near(limit(0.4, 0.3), -0.045),
                  "wrong predicted closing speed");
        }
        for (Stage stage : {Stage::EnterSearchMark, Stage::SearchMark, Stage::RealignMark,
                            Stage::LateralSearchMark, Stage::ExitAlignMark, Stage::ExitLateralTag,
                            Stage::ExitAlignTag, Stage::Backup})
        {
            round.stage = stage;
            check(limit(0.3, 0.4) == 0.3, "prediction outside active recovery");
        }
        round.stage = Stage::FollowMark;
        check(limit(0.249, 0) == 0.249 && limit(0.25, 0) == 0.25 &&
              near(limit(0.251, 0), -0.0003), "prediction threshold not strict");
        check(limit(-0.1, -0.3) == -0.1 && limit(-0.1, 0.3) == -0.1,
              "prediction changed faster retreat");
        config.approach_lookahead_s = 0;
        check(limit(0.4, 0.4) == 0.4, "zero lookahead still predicted");
        config.approach_lookahead_s = 0.1;
        check(limit(0.3, 0.4) == 0.3, "custom lookahead ignored");
        config.approach_lookahead_s = 0.2;
        config.approach_recovery_gain = 0;
        check(limit(0.3, 0.4) == 0, "zero gain did not stop predicted approach");
        config.approach_recovery_gain = 1.5;

        // 斜向时只取法向分量。方位压停后保留预测退速。
        const localization::State oblique{std::acos(-1.0) / 2, 0.27};
        const auto q = app::limit_approach({{0.4, 0}, -0.3}, oblique, {0, 0.3}, true, config);
        check(near(q.scaled(1).velocity.x, 0.4) && near(q.scaled(1).velocity.y, -0.015),
              "prediction did not project both velocities");
        controller::CurrentState current{};
        current.target_position = Vec2{0.27, 0.15};
        current.car_velocity = {0.3, 0};
        const auto projected = app::limit_approach({{0, -0.2}, 0}, state,
                                                   current.car_velocity, true, config);
        const auto capped = app::limit_velocity(projected, config);
        const double scale = app::follow_scale(capped, Target::Tag, current, 0.04, config);
        check(scale == 0 && near(capped.scaled(scale).velocity.x, -0.015),
              "bearing limit erased predicted retreat");
    }

    void reserved_recovery()
    {
        AppConfig config;
        config.min_distance_m = 0.22;
        config.approach_lookahead_s = 0.0;
        const auto limit = [&](Command q, double heading = 0.0)
        {
            const auto projected = app::limit_approach(q, localization::State{heading, 0.20},
                                                       {}, true, config);
            return app::limit_velocity(projected, config);
        };

        // 横向超限只压缩剩余运动。斜向投影后 vx 也不能突破 0.4 m/s。
        const auto capped = limit({{0, 1.6}, 0.4}).scaled(1);
        check(near(capped.velocity.x, -0.03) && near(capped.velocity.y, 0.8) &&
                  near(capped.angular_velocity, 0.2), "speed limit weakened recovery");
        const auto oblique = limit({{-0.4, 0.8}, 0.5}, std::acos(-1.0) / 4);
        const auto full = oblique.scaled(1);
        check(near(full.velocity.x, -0.4) &&
                  near(full.velocity.x + full.velocity.y, -0.03 * std::sqrt(2.0)),
              "oblique recovery exceeded axis limit or lost normal speed");

        // TAG 贴边。方位限制压停追踪时仍保留退速，原有的卡边计数继续生效。
        app::Round round;
        round.stage = app::Stage::ExitFollowTag;
        controller::CurrentState current{};
        current.target_position = Vec2{0.20, 0.10};
        const auto limited = limit({{-0.1, -0.04}, -0.1});
        const double scale = app::follow_scale(limited, Target::Tag, current, 0.04, config);
        const auto stop = limited.scaled(scale);
        check(scale == 0.0 && near(stop.velocity.x, -0.03) && stop.velocity.y == 0 &&
                  stop.angular_velocity == 0, "edge stop lost recovery");
        for (int i = 0; i < config.settle_frames; ++i)
            app::confirm_stage(round, true, false, scale == 0.0, {}, current, {}, config, {});
        check(round.stage == app::Stage::ExitSearchTag, "recovery blocked edge search");

        // 固定退速贡献 −0.06 rad/s，剩余平移和转动贡献 +0.26 rad/s。
        config.follow_left_bearing_rad = std::atan2(0.10, 0.20) + 0.02;
        const auto mixed = limit({{0, -0.04}, -0.1});
        const double partial = app::follow_scale(mixed, Target::Tag, current, 0.04, config);
        const auto sent = mixed.scaled(partial);
        check(near(partial, 0.16 / 0.26) && near(sent.velocity.x, -0.03) &&
                  near(sent.velocity.y, -0.04 * partial) && near(sent.angular_velocity, -0.1 * partial),
              "bearing prediction and final velocity disagree");

        config.approach_recovery_gain = 50;
        const auto retreat = limit({{}, 0.5}).scaled(1);
        check(near(retreat.velocity.x, -0.4) && retreat.angular_velocity == 0.5,
              "reserved retreat exceeded axis limit or suppressed scan");
    }

    void follow_bearing()
    {
        AppConfig config;
        config.bearing_lookahead_s = 0; // 旧的一帧预测，仍限制方位
        controller::CurrentState current{};
        const auto position = [&](double phi)
        {
            current.target_position = Vec2{std::cos(phi), std::sin(phi)};
        };
        const auto scale = [&](Command q, Target target = Target::Tag)
        {
            return app::follow_scale({q, {}}, target, current, 0.1, config);
        };

        position(0.4);
        // 在 p 的切向给 0.2 m/s，再向外转 0.2 rad/s。两项都影响缩放。
        const Command outward{{-0.2 * std::sin(0.4), 0.2 * std::cos(0.4)}, 0.2};
        check(scale(outward) == 1.0, "inward motion was limited");
        check(near(scale({{-outward.velocity.x, -outward.velocity.y}, -0.2}), 0.5),
              "did not combine translation and rotation");

        position(-0.23);
        check(near(scale({{}, 0.8}), 0.25), "right limit should differ from left");
        position(0.5);
        check(scale({{}, -0.2}) == 0.0 && scale({{}, 0.2}) == 1.0,
              "wrong endpoints for infeasible bearing");
        check(near(scale({{}, 10.5}), 0.75 / 1.05), "crossed opposite boundary");
        check(scale({{}, 0}) == 1.0, "zero bearing derivative changed scale");

        // MARK 的 T = (0.3 + 0.2) / 2 + 0.1 = 0.35，TAG 不使用本轮车速。
        current.target_position = Vec2{2, 0};
        current.target_velocity = Vec2{0, 0.3};
        current.car_velocity = {0.1, 0.2};
        current.car_angular_velocity = 0.1;
        config.follow_left_bearing_rad = 0.05;
        check(near(scale({{}, -1}, Target::Mark), 0.15), "wrong MARK compensation");
        check(near(scale({{}, -1}, Target::Tag), 0.5), "TAG should be stationary");
        current.target_velocity.reset();
        check(scale({{}, -1}, Target::Mark) == 1.0, "MARK without velocity was limited");
        current.target_position = Vec2{};
        check(scale({{}, -1}) == 1.0, "zero target range was limited");
        current.target_position.reset();
        check(scale({{}, -1}) == 1.0, "missing target was limited");
        position(0.5);
        config.follow_right_bearing_rad = 0.0;
        check(scale({{}, -1}) == 1.0, "disabled bearing limit applied");
    }

    void bearing_lookahead()
    {
        AppConfig config;
        config.follow_left_bearing_rad = 0.25;
        controller::CurrentState current{};
        current.target_position = Vec2{std::cos(0.20), std::sin(0.20)};
        current.target_velocity = Vec2{};
        const app::LimitedCommand turn{{{}, -0.5}, {}};
        const auto scale = [&](double dt)
        {
            return app::follow_scale(turn, Target::Mark, current, dt, config);
        };

        // 还在界内。0.2 s 前瞻先减半，改为一帧后按实测周期决定是否限速。
        check(near(scale(0.04), 0.5) && near(scale(0.08), 0.5), "wrong default lookahead");
        config.bearing_lookahead_s = 0;
        check(scale(0.04) == 1 && near(scale(0.2), 0.5), "zero did not use frame period");
        config.bearing_lookahead_s = 0.4;
        check(near(scale(0.04), 0.25), "custom lookahead ignored");
        config.follow_left_bearing_rad = 0;
        check(scale(0.04) == 1, "zero left bound did not disable bearing limit");

        // 换向后目标向右，低通仍给向左的速度。前瞻可压停旧方向，但不会代替控制器反向。
        config.follow_left_bearing_rad = 0.25;
        config.follow_right_bearing_rad = 0.42;
        config.bearing_lookahead_s = 0.2;
        current.target_position = Vec2{0.25, 0};
        current.target_velocity = Vec2{0, -1.2};
        current.car_velocity = Vec2{0, 0.6};
        const double dt = 1.0 / 23;
        const auto filtered = app::smooth_follow({{0, -0.6}, 0}, {{0, 0.6}, 0}, dt, 0.1);
        check(filtered.velocity.y > 0 &&
                  app::follow_scale({filtered, {}}, Target::Mark, current, dt, config) == 0,
              "lookahead missed MARK reversal");
        config.bearing_lookahead_s = 0;
        check(app::follow_scale({filtered, {}}, Target::Mark, current, dt, config) == 1,
              "one-frame baseline unexpectedly limited reversal");
    }

    void search()
    {
        using namespace std::chrono_literals;
        using app::Stage;
        AppConfig config;
        const app::Clock::time_point now{};
        app::Round round;
        const auto speed = [&](std::optional<double> heading, auto elapsed, double opening = 0.2)
        {
            return app::scan_omega(round, opening, heading, now + elapsed, config);
        };

        // 进场按时间换向。首次锚定后立即改按小范围摆扫，半区计时从这一拍开始。
        round.enter(Stage::EnterSearchMark, now);
        check(speed({}, 2499ms) == 0.2 && speed({}, 2500ms) == -0.2 &&
              speed({}, 7500ms) == 0.2 && speed({}, 8s, -0.3) == -0.3 &&
              speed({}, 9s, 0) == 0, "opening sweep timing or sign");
        round.last_side = 1;
        check(round.zone == app::SearchZone::Opening, "wrong opening zone");
        check(speed(-0.1, 10s, 0) == 0.2 && speed(-0.3, 11s) == 0.2 &&
              speed(-0.5, 12s) == -0.2 &&
              speed(0, 17999ms) == 0.2, "anchored entry used opening speed or timer");

        check(round.zone == app::SearchZone::Half, "wrong half zone");

        // 进搜索时在半区两侧之外，先朝内转。半区结束时不在中心反向。
        for (double side : {-1.0, 1.0})
        {
            const double bound = -side * 0.5;
            const double toward = side * 0.2;
            round.last_side = side;
            for (double edge : {0.0, side})
            {
                round.enter(Stage::ExitSearchTag, now, edge);
                check(speed(2 * bound, 0s) == -toward, "initial turn past outer bound");
                round.enter(Stage::ExitSearchTag, now, edge);
                check(speed(-bound, 0s) == toward && speed(bound, 2s) == -toward &&
                      speed(bound / 2, 3s) == -toward && speed(0, 4s) == toward &&
                      speed(bound, 7999ms) == -toward && speed(0, 8s) == -toward,
                      "half-zone reversal or expansion");
                check(speed(-0.5, 10s) == -0.2 && speed(0.5, 14s) == 0.2,
                      "full sweep bounds");
            }
        }

        round.last_side = 0;
        round.enter(Stage::ExitSearchTag, now);
        config.search_angular_velocity_radps = -0.35;
        check(speed(0, 0s) == -0.35 && speed(0.5, 2s) == 0.35 &&
              speed(0, 4s) == 0.35, "unknown side did not use full sweep");
        config.search_angular_velocity_radps = 0;
        check(speed(-0.4, 5s) == 0, "disabled search rotated");
        config.search_angular_velocity_radps = 0.2;
        config.search_half_zone_timeout_s = 0;
        round.last_side = 1;
        round.enter(Stage::ExitSearchTag, now);
        check(speed(-0.5, 0s) == -0.2 && speed(0, 1s) == -0.2 &&
              round.zone == app::SearchZone::Full,
              "zero timeout kept half zone");
    }

    void timed_search()
    {
        using namespace std::chrono_literals;
        const AppConfig config;
        const app::Clock::time_point now{};
        app::Round round;
        const auto speed = [&](auto elapsed)
        {
            return app::scan_omega(round, 0, {}, now + elapsed, config);
        };

        // 每 100 ms 一拍，未锚定时相对起点摆扫。半区内每一段只走一次半区宽度。
        for (double side : {-1.0, 1.0})
        {
            round.last_side = side;
            round.enter(app::Stage::ExitSearchTag, now);
            const int steps = 25;
            for (int i = 0; i < 80; ++i)
                check(speed(i * 100ms) == (i / steps % 2 ? -side : side) * 0.2,
                      "unanchored sweep crossed center or missed bound");
            check(speed(8s) == -side * 0.2, "timed expansion reset direction");
        }

        // 30 Hz 左扫 75 拍再回中心，恰好 5 s 时应已换向。
        round.last_side = 1;
        round.enter(app::Stage::ExitSearchTag, now);
        for (int i = 0; i <= 150; ++i)
            check(speed(i * 1'000'000'000ns / 30) == (i < 75 || i == 150 ? 0.2 : -0.2),
                  "timed sweep accumulated rounding error");

        round.last_side = 0;
        round.enter(app::Stage::ExitSearchTag, now);
        // 断帧时首拍命令仅有效 0.5 s，恢复后右界还差 2 s，随后横跨全区需 5 s。
        check(speed(0s) == -0.2 && speed(3s) == -0.2, "expired scan kept integrating");
        for (int i = 1; i <= 70; ++i)
        {
            const double expected = i < 20 || i >= 70 ? -0.2 : 0.2;
            check(speed(3s + i * 100ms) == expected, "unanchored full sweep bounds");
        }
    }

    void lost_side()
    {
        using namespace std::chrono_literals;
        using app::Stage;
        AppConfig config;
        config.follow_left_bearing_rad = 0.25;
        config.follow_right_bearing_rad = 0.32;
        config.exit_search_timeout_s = 8;
        app::Round round;
        controller::CurrentState current{};
        const app::Clock::time_point now{};
        const auto observe = [&](double phi, double vy, bool measured = true)
        {
            current.target_position = Vec2{1, std::tan(phi)};
            current.target_velocity = Vec2{0, vy};
            app::record_side(round, measured, current, config);
            return round.last_side;
        };
        check(observe(0.13, -1) == 1, "entry missed MARK side");
        app::scan_omega(round, 0.2, -0.12, now, config);
        check(observe(-0.2, -1) == 1, "entry changed side after sweep started");
        round.enter(Stage::FollowMark, now);
        check(observe(-0.15, 0) == 1 && observe(-0.17, 1) == -1 &&
              observe(0.11, 1) == 1 && observe(0, -1) == -1 &&
              observe(0.3, 1, false) == -1, "MARK side, velocity or coast");
        current.target_velocity.reset();
        app::record_side(round, true, current, config);
        check(round.last_side == 1, "MARK without velocity lost bearing");
        round.enter(Stage::SearchMark, now);
        check(observe(-0.2, -1) == 1, "flash changed search zone");

        // 横移超时进全区先左转，跟随和对正丢检仍按 TAG 侧别搜索。
        app::StateMachine actions({}, {}, {});
        round.enter(Stage::ExitLateralTag, now);
        check(observe(0.2, 1) == 0, "lateral search inherited a side");
        app::check_timeout(round, actions, now + 8s, config);
        check(round.stage == Stage::ExitSearchTag &&
              app::scan_omega(round, 0.2, 0.0, now + 8s, config) == 0.2 &&
              round.zone == app::SearchZone::Full &&
              app::scan_omega(round, 0.2, -0.3, now + 9s, config) == 0.2 &&
              app::scan_omega(round, 0.2, -0.5, now + 11s, config) == -0.2 &&
              app::scan_omega(round, 0.2, 0.5, now + 16s, config) == 0.2,
              "lateral timeout did not scan left first and reverse at bounds");
        round.enter(Stage::ExitLateralTag, now);
        app::check_timeout(round, actions, now + 8s, config);
        check(app::scan_omega(round, 0.2, {}, now + 8s, config) == 0.2,
              "unanchored exit after lateral timeout did not start left");
        app::Input input{};
        input.tag.stamp_us = 0;
        input.now_us = 500001;
        actions.update(input);
        for (Stage stage : {Stage::ExitFollowTag, Stage::ExitAlignTag})
        {
            round.enter(stage, now);
            check(observe(0.2, 0) == 1 && observe(-0.1, -1) == 1, "TAG center flipped side");
            app::check_timeout(round, actions, now, config);
            check(round.stage == Stage::ExitSearchTag &&
                  app::scan_omega(round, 0, -0.1, now, config) == 0.2 &&
                  app::scan_omega(round, 0, -0.5, now + 2s, config) == -0.2 &&
                  app::scan_omega(round, 0, 0, now + 4s, config) == 0.2,
                  "TAG loss did not use half zone");
        }
        round = {};
        check(round.last_side == 0 && !round.sweep_start, "round retained search state");
    }

    void confirmation()
    {
        using app::Stage;
        AppConfig config;
        config.settle_frames = 2;
        adapter::AdapterConfig adapter;
        app::Round round;
        const app::Clock::time_point now{};
        controller::CurrentState current{};
        const auto confirm = [&](bool measured, bool edge_stop)
        {
            app::record_side(round, measured, current, config);
            const auto window = app::in_deliver_window(current, adapter, config);
            app::confirm_stage(round, measured, false, edge_stop, window, current, now, config, adapter);
        };

        // 普通重找不要求回到方位界内，同样的实测在卡边重找时不能计数。
        round.enter(Stage::SearchMark, now);
        current.target_position = Vec2{0.3, 0.2};
        confirm(true, false);
        confirm(true, false);
        check(round.stage == Stage::FollowMark, "ordinary search required in-bounds bearing");
        round.delivery = app::DeliverState::WaitAck;
        confirm(true, true);
        confirm(false, false);
        confirm(true, true);
        check(round.stage == Stage::FollowMark, "edge count crossed missing observation");
        confirm(true, true);
        check(round.stage == Stage::SearchMark && round.edge_side == 1.0 && round.last_side == 1 &&
              round.delivery == app::DeliverState::WaitAck, "MARK edge transition or delivery state");
        confirm(true, false);
        confirm(true, false);
        check(round.stage == Stage::SearchMark, "same edge immediately reacquired");
        current.target_position = Vec2{0.3, 0};
        confirm(true, false);
        confirm(true, false);
        check(round.stage == Stage::FollowMark && round.edge_side == 0.0,
              "in-bounds MARK did not resume follow");
        adapter.follow_target_position = {0.3, 0.2};
        current.target_position = adapter.follow_target_position;
        current.target_heading = adapter.follow_target_heading;
        current.target_velocity = Vec2{};
        confirm(true, true);
        confirm(true, true);
        check(round.stage == Stage::FollowMark, "ready MARK searched without delivery permission");

        round.enter(Stage::ExitFollowTag, now);
        adapter.approach_target_position = {0.5, 0};
        current.target_position = Vec2{0.5, -0.2};
        confirm(true, true);
        current.target_position = adapter.approach_target_position;
        confirm(true, false);
        check(round.stage == Stage::ExitFollowTag, "edge frames counted toward TAG alignment");
        current.target_position = Vec2{0.5, -0.2};
        confirm(true, true);
        check(round.stage == Stage::ExitFollowTag, "TAG alignment frames counted toward search");
        confirm(true, true);
        check(round.stage == Stage::ExitSearchTag && round.edge_side == -1.0 && round.last_side == -1,
              "right edge did not start TAG search");
        current.target_position = adapter.approach_target_position;
        confirm(true, false);
        confirm(true, false);
        confirm(true, false);
        confirm(true, false);
        check(round.stage == Stage::ExitAlignTag, "TAG did not reacquire and align");
    }

    void tag_recovery()
    {
        using app::Stage;
        AppConfig config;
        config.min_distance_m = 0.22;
        config.approach_lookahead_s = 0.0; // 对照 1.0.5 的当前距离投影
        app::Round round;
        app::StateMachine actions({}, {}, {});
        app::Input input{};
        input.mark = {cv::Vec3d{0, 0, 0.20}, std::nullopt, cv::Vec3d{}, 0};
        actions.update(input);
        actions.tick(app::Action::Align, Target::Mark);
        input.mark = {};
        const auto step = [&](Stage stage, app::Action action)
        {
            round.stage = stage;
            input.now_us += 40000;
            actions.update(input);
            const auto q = actions.tick(action, Target::Tag);
            return app::limit_approach(q, actions.state(), input.car_velocity,
                                       round.active_recovery(), config).scaled(1);
        };

        // 横移不主动退。TAG 首次校正前按 MARK 参照线退，校正后按 TAG 距离判断。
        check(step(Stage::ExitLateralTag, app::Action::SearchLateral).velocity.x == 0,
              "lateral search used active recovery");
        check(near(step(Stage::ExitSearchTag, app::Action::SearchRotate).velocity.x, -0.03),
              "TAG search ignored previous reference");
        input.tag = {cv::Vec3d{0, 0, 0.24}, std::nullopt, cv::Vec3d{}, 120000};
        check(step(Stage::ExitSearchTag, app::Action::SearchRotate).velocity.x == 0,
              "TAG search kept previous reference after correction");
        input.tag = {};
        check(step(Stage::ExitFollowTag, app::Action::Follow).velocity.x == 0,
              "missing TAG above threshold caused retreat");
        input.car_velocity.x = 0.75;
        check(near(step(Stage::ExitFollowTag, app::Action::Follow).velocity.x, -0.015),
              "missing TAG below threshold lost recovery");
    }

    void freshness()
    {
        const AppConfig config;
        const app::Clock::time_point now{};
        app::StateMachine actions({}, {}, {});
        app::Round round;
        round.enter(app::Stage::FollowMark, now);
        round.delivery = app::DeliverState::WaitDelivered;
        app::Input input{};
        input.mark = {cv::Vec3d{0, 0, 0.21}, std::nullopt, cv::Vec3d{}, 0};
        actions.update(input);
        actions.tick(app::Action::Follow, Target::Mark);
        input.mark = {};
        input.now_us = 1900000;
        actions.update(input);
        actions.tick(app::Action::Follow, Target::Mark);

        // 最后 0.1 s 前进 3 cm。重找时 d = 0.18 m，按车速再预测 0.06 m。
        input.car_velocity.x = 0.3;
        input.now_us = 1999999;
        actions.update(input);
        app::check_timeout(round, actions, now, config);
        check(round.stage == app::Stage::FollowMark, "MARK left follow before timeout");
        actions.tick(app::Action::Follow, Target::Mark);

        input.now_us = 2000000;
        actions.update(input);
        app::check_timeout(round, actions, now, config);
        check(round.stage == app::Stage::SearchMark && round.edge_side == 0.0 &&
              round.delivery == app::DeliverState::WaitDelivered,
              "MARK timeout lost pending delivery or selected edge search");
        auto scan = actions.tick(app::Action::SearchRotate, Target::Mark);
        scan = app::search_mark(round, actions.state()->heading, now, config,
                                controller::Controller({}));
        const auto result = app::limit_approach(scan, actions.state(), input.car_velocity,
                                                round.active_recovery(), config).scaled(1);
        check(result.velocity.x == 0 && result.angular_velocity == -0.2,
              "MARK search added a retreat");
    }
} // namespace

int main()
{
    const struct
    {
        const char *name;
        void (*run)();
    } cases[] = {
        {"configuration", configuration},
        {"entry drive", enter_drive},
        {"MARK recovery", mark_recovery},
        {"RFID retry", rfid_retry},
        {"deliver window", deliver_window},
        {"follow bearing", follow_bearing},
        {"velocity", velocity},
        {"approach recovery", approach_recovery},
        {"approach prediction", approach_prediction},
        {"reserved recovery", reserved_recovery},
        {"bearing lookahead", bearing_lookahead},
        {"TAG recovery", tag_recovery},
        {"search", search},
        {"timed search", timed_search},
        {"lost side", lost_side},
        {"confirmation", confirmation},
        {"freshness", freshness},
    };

    int failures = 0;
    for (const auto &test : cases)
    {
        try
        {
            test.run();
            std::cout << "[PASS] " << test.name << '\n';
        }
        catch (const std::exception &error)
        {
            ++failures;
            std::cerr << "[FAIL] " << test.name << " - " << error.what() << '\n';
        }
    }
    return failures == 0 ? 0 : 1;
}
