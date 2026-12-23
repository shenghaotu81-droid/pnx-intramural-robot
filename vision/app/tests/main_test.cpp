// 正式主程序的配置加载、单帧投放窗口和速度限制，直接调用 app 组件库。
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

    // 同一套检查分别读正式模板、完整覆盖和只关闭航向限幅的配置。
    void check_config(const std::string &path, const AppConfig &expected)
    {
        const auto actual = app::load_app_config(path);
        check(actual.display_enabled == expected.display_enabled &&
                  actual.settle_frames == expected.settle_frames &&
                  actual.deliver_settle_frames == expected.deliver_settle_frames,
              "display or confirmation frames mismatch");
        check(actual.scan_flip_interval_s == expected.scan_flip_interval_s &&
                  actual.search_rotate_timeout_s == expected.search_rotate_timeout_s &&
                  actual.full_circle_scan_angular_velocity_radps ==
                      expected.full_circle_scan_angular_velocity_radps,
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
        check(actual.omega_limit_bearing_rad == expected.omega_limit_bearing_rad &&
                  actual.max_vx_mps == expected.max_vx_mps &&
                  actual.max_vy_mps == expected.max_vy_mps,
              "speed limits mismatch");
    }

    void configuration()
    {
        check_config("../config/app.yaml", {});
        check_config("config/app_override.yaml", {false, 4,    7,                // 显示和连续确认
                                                  1.5,   9.0,  -1.25,            // 搜索
                                                  0.25,  1.75, 0.75,             // 无图与两路丢检
                                                  0.06,  0.02, 0.12,  0.09, 3.5, // 投放
                                                  5.5,   0.08, 0.05,             // 退出
                                                  0.35,  0.3,  0.6});            // 限幅限速
        AppConfig disabled;
        disabled.omega_limit_bearing_rad = 0;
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

    void follow_omega()
    {
        AppConfig config;
        controller::CurrentState current{};
        const auto limit = [&](double omega, Target target, double dt)
        {
            return app::limit_follow_omega(omega, target, current, dt, config);
        };

        check(limit(1, Target::Mark, 0.1) == 1, "missing position limited");
        current.target_position = Vec2{};
        check(limit(-1, Target::Tag, 0.1) == -1, "zero range limited");

        // 目标距左右边界各剩 0.02 rad。未测速的 MARK 只考虑转动，首帧按 23 Hz。
        current.car_angular_velocity = 0.3;
        for (double sign : {-1.0, 1.0})
        {
            current.target_position = Vec2{std::cos(0.4), sign * std::sin(0.4)};
            check(near(limit(-sign, Target::Mark, 0.1), -sign * 0.2), "wrong bearing limit");
            check(near(limit(-sign, Target::Mark, 0), -sign * 0.46), "wrong first frame period");
            check(limit(sign, Target::Mark, 0.1) == sign, "inward rotation limited");

            // 已在边界外也只削弱危险方向，不反转、不主动加速。
            current.target_position = Vec2{std::cos(0.55), sign * std::sin(0.55)};
            check(limit(-sign, Target::Mark, 0.1) == 0, "outward rotation retained");
            check(limit(0, Target::Mark, 0.1) == 0, "rotation started outside limit");
            check(limit(sign, Target::Mark, 0.1) == sign, "inward rotation accelerated");
        }

        // 正前方 2 m，0.1 s 内允许转 0.05 rad。MARK 的 b = 0.4 / 2 + 0.3，
        // 静止 TAG 的 b = -0.6 / 2，忽略残留的 MARK 表观速度和车角速度。
        config.omega_limit_bearing_rad = 0.05;
        current.target_position = Vec2{2, 0};
        current.target_velocity = Vec2{0, 0.4};
        current.car_velocity = {0, 0.6};
        check(near(limit(2, Target::Mark, 0.1), 1), "wrong MARK bearing rate");
        check(near(limit(2, Target::Tag, 0.1), 0.2), "wrong TAG bearing rate");

        // 目标偏左，纵横两轴都有速度。相同的速度向量在两条路径中符号相反。
        config.omega_limit_bearing_rad = std::atan2(0.6, 0.8) + 0.05;
        current.target_position = Vec2{0.8, 0.6};
        current.car_velocity = {0.5, 0.25};
        current.target_velocity = current.car_velocity;
        check(near(limit(-2, Target::Mark, 0.1), -0.3), "wrong MARK cross product");
        check(near(limit(-2, Target::Tag, 0.1), -0.4), "wrong TAG cross product");
        config.omega_limit_bearing_rad = 0;
        check(limit(-2, Target::Tag, 0.1) == -2, "disabled limiter changed rotation");
    }

    // 两轴分别限速，单轴超限不缩放另一轴。
    void velocity()
    {
        const AppConfig config;
        for (double sign : {-1.0, 1.0})
        {
            const auto both = app::limit_velocity({sign, -sign}, config);
            check(both.x == sign * 0.4 && both.y == -sign * 0.8, "wrong velocity limits");
            const auto one = app::limit_velocity({sign, sign * 0.6}, config);
            check(one.x == sign * 0.4 && one.y == sign * 0.6, "other axis scaled");
        }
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
        {"follow omega", follow_omega},
        {"velocity", velocity},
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
