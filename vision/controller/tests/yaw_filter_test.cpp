#include "controller/controller.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
    using namespace controller;

    void check(bool condition, const char *message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    void check_update(YawFilter &filter, double raw_yaw, std::int64_t stamp,
                      double expected_yaw, std::int64_t expected_stamp)
    {
        const double yaw = filter.update(raw_yaw, stamp);
        if (std::abs(wrap_angle(yaw - expected_yaw)) > 1e-12 || filter.last_accepted_yaw_us() != expected_stamp)
            throw std::runtime_error("yaw update mismatch at stamp " + std::to_string(stamp));
    }

    void check_reacquisition()
    {
        YawFilter filter({});
        check_update(filter, 0.0, 0, 0.0, 0);
        check_update(filter, 0.35, 1, 0.0, 0);
        check_update(filter, 0.35, 2, 0.0, 0);
        check_update(filter, 0.35, 3, 0.085, 3);
        check_update(filter, 0.35, 4, 0.170, 4);
        check_update(filter, 0.35, 5, 0.255, 5);
        check_update(filter, 0.35, 6, 0.3025, 6);
    }

    void check_window_and_equalities()
    {
        YawFilter filter({0.125, 0.5, 0.0625});
        check_update(filter, 0.0, 0, 0.0, 0);
        check_update(filter, 0.25, 1, 0.0, 0);
        check_update(filter, 0.3125, 2, 0.0, 0);
        check_update(filter, 0.375, 3, 0.0, 0);

        filter.reset();
        check_update(filter, 0.0, 4, 0.0, 4);
        check_update(filter, 0.25, 5, 0.0, 4);
        check_update(filter, 0.28125, 6, 0.0, 4);
        check_update(filter, 0.3125, 7, 0.0625, 7);
        check_update(filter, 0.34375, 8, 0.0625, 7);
        check_update(filter, 0.1875, 9, 0.125, 9);
        check_update(filter, 0.34375, 10, 0.125, 9);
        check_update(filter, 0.34375, 11, 0.125, 9);
        check_update(filter, 0.34375, 12, 0.1875, 12);
    }

    void check_wrapping()
    {
        const double pi = std::acos(-1.0);
        for (double direction : {-1.0, 1.0})
        {
            YawFilter filter({});
            check_update(filter, direction * 2.7, 0, direction * 2.7, 0);
            check_update(filter, direction * (pi - 0.02), 1, direction * 2.7, 0);
            check_update(filter, direction * (-pi + 0.02), 2, direction * 2.7, 0);
            check_update(filter, direction * (-pi + 0.01), 3, direction * 2.785, 3);
        }
    }

    // 切目标时只打断重捕。用外部朝向算速度不能改变滤波值、时戳或重捕进度。
    void check_split_update()
    {
        Controller controller({});
        controller.update_yaw(0.10, 100);
        controller.update_yaw(0.45, 101);
        controller.update_yaw(0.45, 102);
        check(controller.update_yaw(std::nullopt) == 0.10, "missing yaw lost the estimate");
        controller.update_yaw(0.45, 103);
        controller.update_yaw(0.45, 104);
        check(controller.last_accepted_yaw_us() == 100, "old samples entered the new window");

        CurrentState current{};
        current.target_heading = 0.45;
        DesiredState desired{};
        desired.target_heading = 0.05;
        const auto command = controller.compute(current, desired, -0.15);
        check(std::abs(command.angular_velocity + 0.60) < 1e-12, "external heading ignored");
        desired.angular_velocity = 0.30;
        check(controller.compute(current, desired, -0.15).angular_velocity == 0.30,
              "angular override ignored");
        check(controller.smoothed_yaw() == 0.10 && controller.last_accepted_yaw_us() == 100,
              "compute changed the yaw estimate or timestamp");
        check(std::abs(controller.update_yaw(0.45, 105) - 0.185) < 1e-12,
              "compute interrupted reacquisition");
    }

    void check_controller_freshness()
    {
        Controller controller({});
        CurrentState current{};
        DesiredState desired{};
        desired.target_heading = 0.0;
        controller.update(current, desired, 100);
        check(!controller.last_accepted_yaw_us(), "startup without yaw has a timestamp");
        check(controller.smoothed_yaw() == 0.0, "startup without yaw has a nonzero estimate");

        current.target_heading = 0.10;
        controller.update(current, desired, 101);
        check(controller.smoothed_yaw() == 0.10, "first yaw was not exposed");
        current.target_heading = 0.45;
        controller.update(current, desired, 102);
        controller.update(current, desired, 103);
        current.target_heading.reset();
        controller.update(current, desired, 104);
        check(controller.last_accepted_yaw_us() == 101, "rejection or missing yaw refreshed timestamp");
        check(controller.smoothed_yaw() == 0.10, "rejection or missing yaw changed estimate");

        current.target_heading = 0.45;
        controller.update(current, desired, 105);
        controller.update(current, desired, 106);
        check(controller.last_accepted_yaw_us() == 101, "missing yaw did not interrupt confirmation");
        const auto command = controller.update(current, desired, 107);
        check(std::abs(controller.smoothed_yaw() - 0.185) < 1e-12, "expected bounded reacquisition step");
        check(controller.last_accepted_yaw_us() == 107 && std::abs(command.angular_velocity - 0.555) < 1e-12,
              "reacquired yaw did not update timestamp and command together");

        current.target_heading.reset();
        controller.update(current, desired, 108);
        current.target_heading = 0.45;
        controller.update(current, desired, 109);
        controller.update(current, desired, 110);
        check(controller.last_accepted_yaw_us() == 107, "missing yaw did not interrupt an active reacquisition");

        current.target_heading = 0.185;
        controller.update(current, desired, 111);
        check(controller.last_accepted_yaw_us() == 111, "accepted unchanged yaw did not refresh timestamp");
        current.target_heading = 0.085;
        desired.angular_velocity = 0.6;
        controller.update(current, desired);
        check(!controller.last_accepted_yaw_us(), "untimed update retained an unrelated timestamp");
        check(std::abs(controller.smoothed_yaw() - 0.135) < 1e-12, "angular override hid untimed EMA estimate");
        desired.angular_velocity.reset();
        controller.update(current, desired, 112);
        controller.reset();
        check(!controller.last_accepted_yaw_us(), "reset retained the timestamp");
        check(controller.smoothed_yaw() == 0.0, "reset retained the yaw estimate");
        current.target_heading = -0.70;
        check(std::abs(controller.update(current, desired, 113).angular_velocity + 2.1) < 1e-12 &&
                  controller.last_accepted_yaw_us() == 113 && controller.smoothed_yaw() == -0.70,
              "first yaw after reset did not initialize");
    }
}

int main()
{
    try
    {
        check_reacquisition();
        check_window_and_equalities();
        check_wrapping();
        check_split_update();
        check_controller_freshness();
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
