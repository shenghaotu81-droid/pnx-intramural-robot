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
                  actual.settle_frames == expected.settle_frames &&
                  actual.deliver_settle_frames == expected.deliver_settle_frames,
              "display or confirmation frames mismatch");
        check(actual.scan_flip_interval_s == expected.scan_flip_interval_s &&
                  actual.search_rotate_timeout_s == expected.search_rotate_timeout_s &&
                  actual.fallback_scan_min_heading_rad == expected.fallback_scan_min_heading_rad &&
                  actual.fallback_scan_max_heading_rad == expected.fallback_scan_max_heading_rad &&
                  actual.fallback_scan_angular_velocity_radps ==
                      expected.fallback_scan_angular_velocity_radps,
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
                  actual.follow_left_bearing_rad == expected.follow_left_bearing_rad &&
                  actual.follow_right_bearing_rad == expected.follow_right_bearing_rad &&
                  actual.max_vx_mps == expected.max_vx_mps &&
                  actual.max_vy_mps == expected.max_vy_mps,
              "speed limits mismatch");
    }

    void configuration()
    {
        check_config("../config/app.yaml", {});
        check_config("config/app_override.yaml", {false, 4,    7,                // 显示和连续确认
                                                  1.5, 9.0, -1.45, 1.65, -1.25,  // 搜索
                                                  0.25,  1.75, 0.75,             // 无图与两路丢检
                                                  0.06,  0.02, 0.12,  0.09, 3.5, // 投放
                                                  5.5,   0.08, 0.05,             // 退出
                                                  0.12, 0.24, 0.0,                // 平滑和近距保护
                                                  0.35, 0.28, 0.3, 0.6});         // 方位和速度上限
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

    void deliver_window()
    {
        using app::in_deliver_window;
        const AppConfig config;
        const Vec2 stopped{};
        const double turn = 2 * std::acos(-1.0);

        // 位置和航向的正负边界均可投。角差先包角，越界时单独检查每一项。
        for (double sign : {-1.0, 1.0})
        {
            check(
                in_deliver_window({sign * 0.04, -sign * 0.03}, sign * 0.15, stopped, true, config),
                "position or heading boundary rejected");
            check(in_deliver_window({}, sign * (turn - 0.1), stopped, true, config),
                  "wrapped heading rejected");
            check(!in_deliver_window({sign * 0.041, 0}, 0, stopped, true, config),
                  "longitudinal error accepted");
            check(!in_deliver_window({0, sign * 0.031}, 0, stopped, true, config),
                  "lateral error accepted");
            check(!in_deliver_window({}, sign * 0.151, stopped, true, config),
                  "heading error accepted");
        }

        // 两轴都未超限时模长仍可能超限。缺速度与实测静止要分开。
        check(in_deliver_window({}, 0, Vec2{0.06, -0.07}, true, config), "slow motion rejected");
        check(!in_deliver_window({}, 0, Vec2{0.08, -0.08}, true, config), "fast motion accepted");
        check(!in_deliver_window({}, 0, Vec2{-0.1, 0}, true, config), "speed boundary accepted");
        check(!in_deliver_window({}, 0, std::nullopt, true, config), "missing velocity accepted");
        check(!in_deliver_window({}, 0, stopped, false, config), "delivery without permission");

        // 核对配置覆盖后的窗口，纵向放宽、横向收紧。
        const auto tuned = app::load_app_config("config/app_override.yaml");
        check(in_deliver_window({0.05, 0}, 0, stopped, true, tuned), "custom x tolerance ignored");
        check(!in_deliver_window({0, 0.025}, 0, stopped, true, tuned),
              "custom y tolerance ignored");
    }

    void velocity()
    {
        const AppConfig config;
        const Command raw{{0.3, 1.6}, 0.4};
        const auto capped = app::limit_velocity(raw, config);
        check(near(capped.velocity.x, 0.15) && near(capped.velocity.y, 0.8) &&
                  near(capped.angular_velocity, 0.2),
              "lateral limit did not scale all axes");
        const auto reverse = app::limit_velocity({{-0.8, -0.6}, -0.4}, config);
        check(near(reverse.velocity.x, -0.4) && near(reverse.velocity.y, -0.3) &&
                  near(reverse.angular_velocity, -0.2),
              "longitudinal limit did not scale all axes");
        check(app::limit_velocity({{}, -1.0}, config).angular_velocity == -1.0,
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
        const auto projected = app::limit_approach(smooth, near_line, 0.2, 0.0);
        check(projected.velocity.x == 0.0, "filter history escaped approach limit");
        check(app::limit_approach(smooth, localization::State{0, 0.2}, 0.2, 1.5).velocity.x ==
                  smooth.velocity.x &&
              app::limit_approach(smooth, std::nullopt, 0.2, 1.5).velocity.x == smooth.velocity.x &&
              app::limit_approach(smooth, localization::State{0, -0.1}, 0, 1.5).velocity.x ==
                  smooth.velocity.x,
              "inapplicable projection changed command");
        const auto tangent = app::limit_approach({{0, 0.3}, 0.4}, near_line, 0.2, 0);
        check(app::limit_approach({{-0.1, 0.3}, 0.4}, near_line, 0.2, 0).velocity.x == -0.1 &&
              tangent.velocity.x == 0 && tangent.velocity.y == 0.3,
              "retreat or tangent motion changed");

        const auto lateral = app::limit_approach({{0, -0.1}, 0.4},
                                                 localization::State{-std::acos(-1.0) / 6, 0.19},
                                                 0.2, 0.0);
        check(near(lateral.velocity.x, -0.025 * std::sqrt(3.0)) &&
                  near(lateral.velocity.y, -0.075) && lateral.angular_velocity == 0.4,
              "oblique lateral projection");
    }

    void approach_recovery()
    {
        using app::Stage;
        AppConfig config;
        config.min_distance_m = 0.22;
        app::Round round;
        const auto limit = [&](Command command, double heading = 0.0)
        {
            return app::limit_approach(command, localization::State{heading, 0.20},
                                       config.min_distance_m, round.recovery_gain(config));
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
        const auto capped = app::limit_velocity(limit({{0, 1.6}, 0.4}), config);
        check(near(capped.velocity.x, -0.015) && near(capped.velocity.y, 0.8) &&
                  near(capped.angular_velocity, 0.2), "recovery bypassed common scaling");

        // 斜向重找时沿法向退，保留扫转。进场和退出段仍只去掉靠近分量。
        round.stage = Stage::SearchMark;
        const auto scan = limit({{}, -0.5}, std::acos(-1.0) / 6);
        check(near(scan.velocity.x, -0.015 * std::sqrt(3.0)) &&
                  near(scan.velocity.y, -0.015) && scan.angular_velocity == -0.5,
              "oblique search recovery");
        for (Stage stage : {Stage::EnterSearchMark, Stage::ExitAlignMark, Stage::ExitLateralTag,
                            Stage::ExitSearchTag, Stage::ExitFollowTag, Stage::ExitAlignTag,
                            Stage::Backup})
        {
            round.stage = stage;
            check(limit({}).velocity.x == 0 && limit({{0.1, 0}, 0}).velocity.x == 0,
                  "unexpected recovery or approach outside MARK follow and search");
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

    void follow_bearing()
    {
        AppConfig config;
        controller::CurrentState current{};
        const auto position = [&](double phi)
        {
            current.target_position = Vec2{std::cos(phi), std::sin(phi)};
        };
        const auto scale = [&](Command q, Target target = Target::Tag)
        {
            return app::follow_scale(q, target, current, 0.1, config);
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

    void search()
    {
        using namespace std::chrono_literals;
        const AppConfig config;
        const app::ActionsConfig actions;
        const app::Clock::time_point now{};
        app::Round round;
        round.enter(app::Stage::EnterSearchMark, now);
        const auto speed = [&](double omega, std::optional<double> heading, auto elapsed)
        {
            return app::scan_omega(round, omega, heading, now + elapsed, config, actions);
        };
        check(speed(0.5, {}, 1s) == 0.5 && speed(0.5, {}, 2s) == -0.5 &&
              speed(0.5, {}, 6s) == 0.5, "timed sweep directions");
        check(speed(-0.5, 0.0, 7s) == -0.5 && speed(-0.5, 0.0, 14999ms) == -0.5,
              "fallback ran before timeout");
        check(speed(0.5, 1.05, 15s) == -1.0 && speed(0.5, 1.3, 16s) == -1.0,
              "fallback lost direction past ordinary bound");
        check(speed(-0.5, 1.57, 17s) == 1.0 && speed(-0.5, -1.7, 18s) == -1.0,
              "fallback did not turn inward");

        round.enter(app::Stage::ExitSearchTag, now, -1.0);
        check(speed(0.5, {}, 0s) == -0.5 && speed(0.5, {}, 2s) == 0.5,
              "unanchored edge search ignored starting side");
        round.enter(app::Stage::ExitSearchTag, now, 1.0);
        check(speed(-0.5, 0.1, 0s) == 0.5 && speed(-0.5, 0.0, 1s) == 0.5 &&
              speed(0.5, -1.05, 2s) == -0.5, "anchored edge search lost direction");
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
            app::confirm_stage(round, measured, false, edge_stop, current, now, config, adapter);
        };

        round.enter(Stage::FollowMark, now);
        round.delivery = app::DeliverState::WaitAck;
        current.target_position = Vec2{0.3, 0.2};
        confirm(true, true);
        confirm(false, false);
        confirm(true, true);
        check(round.stage == Stage::FollowMark, "edge count crossed missing observation");
        confirm(true, true);
        check(round.stage == Stage::SearchMark && round.edge_side == 1.0 &&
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
        check(round.stage == Stage::ExitSearchTag && round.edge_side == -1.0,
              "right edge did not start TAG search");
        current.target_position = adapter.approach_target_position;
        confirm(true, false);
        confirm(true, false);
        confirm(true, false);
        confirm(true, false);
        check(round.stage == Stage::ExitAlignTag, "TAG did not reacquire and align");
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

        // 丢检最后 0.1 s 前进 3 cm。切搜索当帧按推算的 d = 0.18 m 退让。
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
        const auto scan = actions.tick(app::Action::SearchRotate, Target::Mark);
        const auto result = app::limit_approach(scan, actions.state(), config.min_distance_m,
                                                round.recovery_gain(config));
        check(near(result.velocity.x, -0.03) && result.angular_velocity == 0.5,
              "MARK search did not recover from integrated distance");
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
        {"deliver window", deliver_window},
        {"follow bearing", follow_bearing},
        {"velocity", velocity},
        {"approach recovery", approach_recovery},
        {"search", search},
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
