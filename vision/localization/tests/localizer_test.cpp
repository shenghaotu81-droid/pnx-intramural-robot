#include "localization/localizer.hpp"

#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>

namespace
{
    using localization::Localizer;
    using localization::State;

    constexpr double pi = 3.14159265358979323846;
    constexpr double tolerance = 1e-12;

    struct Checks
    {
        int total = 0;
        int failed = 0;

        void empty(const std::string &name, const Localizer &localizer)
        {
            ++total;
            if (const auto actual = localizer.state())
            {
                ++failed;
                std::cerr << name << " expected nullopt, got (" << actual->heading << ", "
                          << actual->lateral_distance << ")\n";
            }
        }

        void exact(const std::string &name, const Localizer &localizer, State expected)
        {
            ++total;
            const auto actual = localizer.state();
            if (actual && actual->heading == expected.heading &&
                actual->lateral_distance == expected.lateral_distance)
                return;

            ++failed;
            std::cerr << name << " expected exactly (" << expected.heading << ", "
                      << expected.lateral_distance << "), got ";
            if (actual)
                std::cerr << "(" << actual->heading << ", " << actual->lateral_distance << ")\n";
            else
                std::cerr << "nullopt\n";
        }

        void expect(const std::string &name, const Localizer &localizer, State expected,
                    double distance_tolerance = tolerance)
        {
            ++total;
            const auto actual = localizer.state();
            if (!actual)
            {
                ++failed;
                std::cerr << name << " expected a state, got nullopt\n";
                return;
            }

            // 先检查范围再比较方向，允许 ±π 表示同一方向，同时检出漏掉的整圈归一化。
            const double angle_error = std::remainder(actual->heading - expected.heading, 2 * pi);
            const double distance_error = actual->lateral_distance - expected.lateral_distance;
            if (std::abs(actual->heading) <= pi && std::abs(angle_error) <= tolerance &&
                std::abs(distance_error) <= distance_tolerance)
                return;

            ++failed;
            std::cerr << name << " expected (heading, lateral_distance) = (" << expected.heading
                      << ", " << expected.lateral_distance << "), got (" << actual->heading << ", "
                      << actual->lateral_distance << "), errors (" << angle_error << ", "
                      << distance_error << ")\n";
        }
    };

    void state_transitions(Checks &checks)
    {
        Localizer loc;
        checks.empty("initial", loc);
        loc.update(1, -2, 3, 0.5);
        checks.empty("update before set", loc);

        State anchor{0.25, 2.5};
        loc.set(anchor);
        anchor = {-0.75, 3};
        checks.exact("set copies input", loc, {0.25, 2.5});
        auto copy = loc.state();
        if (copy)
            *copy = anchor;
        checks.exact("read returns a snapshot", loc, {0.25, 2.5});

        loc.update(1, 2, 3, 0);
        checks.exact("zero dt", loc, {0.25, 2.5});
        loc.update(-1, 2, -3, -0.2);
        checks.exact("negative dt", loc, {0.25, 2.5});
        loc.update(0, 0, 0, 0.2);
        checks.expect("stationary", loc, {0.25, 2.5});

        loc.update(1, 2, 3, 0.5);
        loc.set({pi / 2, 4});
        checks.exact("correction replaces both fields", loc, {pi / 2, 4});
        loc.update(1, 2, 0, 0.25);
        checks.expect("advance from correction", loc, {pi / 2, 3.5});

        loc.reset();
        checks.empty("reset", loc);
        loc.update(2, 3, 4, 0.5);
        checks.empty("update after reset", loc);
        loc.reset();
        checks.empty("repeated reset", loc);
        loc.set({0, 1});
        loc.update(-1, 0, 0, 0.25);
        checks.expect("anchor again", loc, {0, 1.25});
    }

    void anchor_and_time(Checks &checks)
    {
        // set 原样覆盖，只有有效积分才归一化。用超出一圈的初值区分零时长和有效步。
        const State measured{2 * pi + 0.5, -0.75};
        Localizer loc;
        Localizer other;
        loc.set(measured);
        other.set({-0.25, 1.5});
        checks.exact("raw measurement", loc, measured);
        loc.update(1, 2, 3, 0);
        checks.exact("zero dt before normalization", loc, measured);
        loc.update(1, 2, 3, -1);
        checks.exact("negative dt before normalization", loc, measured);
        loc.update(0, 0, 0, 1);
        checks.expect("first valid step normalizes", loc, {0.5, -0.75});
        loc.reset();
        checks.exact("independent anchors", other, {-0.25, 1.5});
    }

    struct Motion
    {
        double vx, vy, omega, dt;
    };

    void advance(Localizer &loc, Motion motion)
    {
        loc.update(motion.vx, motion.vy, motion.omega, motion.dt);
    }

    void translation(Checks &checks)
    {
        // 初始 d = 2 m。斜向用 3-4-5 三角形给出法线与切线。
        const double a = std::atan2(3.0, 4.0);
        const struct
        {
            const char *name;
            double heading;
            Motion motion;
            double distance;
        } cases[] = {
            {"forward", 0, {0.8, 0, 0, 0.25}, 1.8},
            {"backward", 0, {-0.4, 0, 0, 1.5}, 2.6},
            {"left parallel", 0, {0, 1, 0, 1}, 2},
            {"right parallel", 0, {0, -1, 0, 1}, 2},
            {"oblique left", a, {0, 1, 0, 0.5}, 1.7},
            {"oblique right", a, {0, -1, 0, 0.5}, 2.3},
            {"negative heading", -a, {0, 1, 0, 0.5}, 2.3},
            {"normal", a, {0.8, 0.6, 0, 0.5}, 1.5},
            {"tangent", a, {-0.6, 0.8, 0, 0.5}, 2},
            {"facing away", pi, {1, 0, 0, 0.5}, 2.5},
            {"cross reference line", 0, {1, 0, 0, 2.5}, -0.5},
        };
        for (const auto &test : cases)
        {
            Localizer loc;
            loc.set({test.heading, 2});
            advance(loc, test.motion);
            checks.expect(test.name, loc, {test.heading, test.distance});
        }
    }

    void rotation(Checks &checks)
    {
        const struct
        {
            const char *name;
            double start, omega, dt, end;
        } cases[] = {
            {"left turn", 0.4, 0.8, 0.25, 0.2},
            {"right turn", -0.4, -0.8, 0.25, -0.2},
            {"reach +pi", 0, -pi, 1, pi},
            {"reach -pi", 0, pi, 1, -pi},
            {"cross +pi", pi - 0.1, -0.3, 1, -pi + 0.2},
            {"cross -pi", -pi + 0.1, 0.3, 1, pi - 0.2},
            {"multiple left turns", 0.25, 2 * pi, 3.25, 0.25 - pi / 2},
            {"multiple right turns", -0.25, -2 * pi, 3.25, -0.25 + pi / 2},
        };
        for (const auto &test : cases)
        {
            Localizer loc;
            loc.set({test.start, 1.25});
            loc.update(0, 0, test.omega, test.dt);
            checks.expect(test.name, loc, {test.end, 1.25});
        }
    }

    void arcs(Checks &checks)
    {
        // 初始正对。|omega| = 1 时，四分之一圈内前向位移投影为 vx，左向为 ∓vy。
        const struct
        {
            const char *name;
            Motion motion;
            State expected;
        } cases[] = {
            {"forward left arc", {1, 0, 1, pi / 2}, {-pi / 2, 2}},
            {"lateral left arc", {0, 1, 1, pi / 2}, {-pi / 2, 4}},
            {"mixed left arc", {1, 0.5, 1, pi / 2}, {-pi / 2, 2.5}},
            {"mixed right arc", {1, 0.5, -1, pi / 2}, {pi / 2, 1.5}},
            {"half circle", {1, -0.5, 2, pi / 2}, {-pi, 2.5}},
            {"full circle", {-0.5, 0.75, -2, pi}, {0, 3}},
        };
        for (const auto &test : cases)
        {
            Localizer loc;
            loc.set({0, 3});
            advance(loc, test.motion);
            checks.expect(test.name, loc, test.expected);
        }
    }

    // 从固定世界系看车体走过的弦。参照法线沿世界 +x，车头方位与 heading 反号。
    // 中点速度乘以时长和有符号系数 sin(h)/h 得到弦位移。h 为半转角。
    struct WorldPose
    {
        long double yaw;
        long double x;

        void move(Motion m)
        {
            const long double h = static_cast<long double>(m.omega) * m.dt / 2;
            const long double scale = h == 0 ? 1 : std::sin(h) / h;
            x += m.dt * scale * (m.vx * std::cos(yaw + h) - m.vy * std::sin(yaw + h));
            yaw += 2 * h;
        }

        State relative_to(double line_x) const
        {
            return {static_cast<double>(std::remainder(-yaw, 2 * std::acos(-1.0L))),
                    static_cast<double>(line_x - x)};
        }
    };

    void near_zero(Checks &checks)
    {
        // 放大时间间隔，让直线分支与圆弧分支的距离差可测。两者都应更新朝向。
        constexpr double threshold = 1e-9;
        for (double sign : {-1.0, 1.0})
        {
            const std::string direction = sign > 0 ? "left" : "right";
            Localizer loc;
            loc.set({0, 1});
            loc.update(0.125, 1, sign * threshold / 2, 100);
            checks.expect(direction + " below threshold", loc, {-sign * 5e-8, -11.5});

            for (double omega : {sign * threshold, sign * 2 * threshold})
            {
                WorldPose world{0, 0};
                const Motion motion{0.125, 1, omega, 100};
                world.move(motion);
                loc.set({0, 1});
                advance(loc, motion);
                // cos 的近等值相减后除以极小的角速度，会放大浮点舍入误差。
                const double roundoff =
                    2 * std::numeric_limits<double>::epsilon() / std::abs(omega);
                const char *label =
                    std::abs(omega) == threshold ? " at threshold" : " above threshold";
                checks.expect(direction + label, loc, world.relative_to(1), roundoff);
            }
        }
    }

    void trajectory(Checks &checks)
    {
        constexpr double line_x = 4;
        WorldPose world{2.9, 0.75};
        Localizer loc;
        loc.set({-2.9, 3.25});
        const Motion steps[] = {
            {0.75, -0.4, 1.3, 0.5},  {-0.3, 0.2, -2.1, 0.9}, {0, -0.2, 0, 0.04},
            {0.4, 0.3, 0, 0.08},     {0, 0, -0.5, 1.25},     {0.7, -0.2, 1.5, 0.03},
            {-0.2, 0.4, -1.6, 0.01}, {-0.6, 0.2, 2.5, 3.25},
        };
        int index = 0;
        for (const Motion step : steps)
        {
            world.move(step);
            advance(loc, step);
            checks.expect("trajectory step " + std::to_string(++index), loc,
                          world.relative_to(line_x));
        }
    }

    void subdivision(Checks &checks)
    {
        // 车体系速度恒定时，一次积分和拆成多步应到达相同终点。
        for (double omega : {-1.25, 0.0, 1.25})
        {
            const Motion whole{0.75, -0.25, omega, 8};
            WorldPose world{-0.7, 0};
            world.move(whole);
            const State expected = world.relative_to(5);
            for (int count : {1, 16, 256})
            {
                Localizer loc;
                loc.set({0.7, 5});
                for (int i = 0; i < count; ++i)
                    loc.update(whole.vx, whole.vy, whole.omega, whole.dt / count);
                checks.expect("omega=" + std::to_string(omega) + " steps=" + std::to_string(count),
                              loc, expected);
            }
        }
    }
} // namespace

int main()
{
    const struct
    {
        const char *name;
        void (*run)(Checks &);
    } groups[] = {
        {"state transitions", state_transitions},
        {"anchor and time", anchor_and_time},
        {"translation", translation},
        {"rotation", rotation},
        {"arcs", arcs},
        {"near zero", near_zero},
        {"trajectory", trajectory},
        {"subdivision", subdivision},
    };

    std::cerr << std::setprecision(std::numeric_limits<double>::max_digits10);
    int total = 0, failed = 0;
    for (const auto &group : groups)
    {
        Checks checks;
        group.run(checks);
        total += checks.total;
        failed += checks.failed;
        std::cout << (checks.failed == 0 ? "[PASS] " : "[FAIL] ") << group.name << " ("
                  << checks.total - checks.failed << "/" << checks.total << ")\n";
    }
    std::cout << total - failed << "/" << total << " checks passed\n";
    return failed == 0 ? 0 : 1;
}
