// 逐帧调用动作库公开接口，核对车体系速度、定位状态和两路观测。
#include "actions_config_loader.hpp"
#include "state_machine.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

namespace
{
    using adapter::Target;
    using app::Action;
    using app::Input;
    using app::StateMachine;

    void check(bool ok, const char *message)
    {
        if (!ok)
            throw std::runtime_error(message);
    }

    bool near(double actual, double expected)
    {
        return std::abs(actual - expected) < 1e-9;
    }

    // 按默认安装旋转反推相机系位置和姿态。x 向前，y 向左，yaw 逆时针为正。
    app::TargetObservation observation(std::int64_t stamp, double x, double y, double yaw)
    {
        return {cv::Vec3d{-y, 0, x}, std::nullopt, cv::Vec3d{0, -yaw, 0}, stamp};
    }

    controller::Command step(StateMachine &machine, const Input &input, Action action,
                             Target target = Target::Mark)
    {
        machine.update(input);
        return machine.tick(action, target);
    }

    void expect_command(controller::Command actual, double vx, double vy, double omega)
    {
        if (near(actual.velocity.x, vx) && near(actual.velocity.y, vy) &&
            near(actual.angular_velocity, omega))
            return;
        std::cerr << "expected (" << vx << ", " << vy << ", " << omega << "), got ("
                  << actual.velocity.x << ", " << actual.velocity.y << ", "
                  << actual.angular_velocity << ")\n";
        throw std::runtime_error("command mismatch");
    }

    void expect_state(const StateMachine &machine, double heading, double distance)
    {
        const auto state = machine.state();
        check(state && near(state->heading, heading), "heading mismatch");
        check(near(state->lateral_distance, distance), "distance mismatch");
    }

    void check_config(const std::string &path, const app::ActionsConfig &expected)
    {
        const auto actual = app::load_actions_config(path);
        if (actual.search_lateral_velocity != expected.search_lateral_velocity ||
            actual.heading_deadband != expected.heading_deadband)
            throw std::runtime_error(path + " config mismatch");
    }

    void configuration()
    {
        check_config("../config/actions.yaml", {});
        check_config("config/actions_override.yaml", {0.2, 0.125});

        // 平移速度显式写零，省略的死区保留默认值。
        app::ActionsConfig stopped;
        stopped.search_lateral_velocity = 0;
        check_config("config/lateral_stop.yaml", stopped);
        try
        {
            app::load_actions_config("config/missing.yaml");
        }
        catch (const std::runtime_error &error)
        {
            check(std::string(error.what()) == "ACTIONS_CONFIG_OPEN_FAILED:config/missing.yaml",
                  "missing file error mismatch");
            return;
        }
        throw std::runtime_error("missing file accepted");
    }

    void follow()
    {
        adapter::AdapterConfig adapter;
        adapter.translation = {0.25, 0, 0};
        adapter.approach_target_position = {0.75, 0.1};
        controller::ControllerConfig controller;
        controller.position = {2.0, 4.0, 0.5, 0.2};
        controller.heading.gain = 1.0;
        StateMachine machine({}, adapter, controller);
        Input input{};
        expect_command(step(machine, input, Action::Follow), 0, 0, 0);
        input.mark = observation(0, 0.75, 0.25, 0);
        input.mark.rvec.reset();
        input.mark.velocity_camera = cv::Vec3d{-0.5, 0, 0.25};
        input.tag = observation(0, 0.5, -0.25, 0.04);
        input.car_velocity = {0.25, -0.25};
        input.car_angular_velocity = 1.0;
        machine.update(input);

        // 显示查询在 tick 前可用。平移外参加到位置，速度只旋转。
        const auto mark = machine.target_position(Target::Mark).value();
        const auto tag = machine.target_position(Target::Tag).value();
        const auto velocity = machine.target_velocity(Target::Mark).value();
        check(near(mark.x, 1) && near(mark.y, 0.25) && near(tag.x, 0.75) && near(tag.y, -0.25),
              "target positions");
        check(near(velocity.x, 0.25) && near(velocity.y, 0.5) &&
                  !machine.target_velocity(Target::Tag),
              "target velocities");

        // MARK 无 yaw，仅平移。位置 P 为 (1, 1)，补偿自车运动后前馈为 (0.125, 0.25)。
        expect_command(machine.tick(Action::Follow, Target::Mark), 1.125, 1.25, 0);
        check(!machine.state(), "unselected TAG anchored MARK");
        input.now_us = 10000;
        input.mark = {};
        input.tag.stamp_us = input.now_us;
        expect_command(step(machine, input, Action::Follow, Target::Tag), 0, -1.4, 0.04);
        check(!machine.target_position(Target::Mark) && !machine.target_velocity(Target::Mark),
              "stale MARK getters");

        // 同一小角度，Follow 无死区，Align 有死区。丢位置后仍按积分得到的 θ 控航向。
        expect_command(step(machine, input, Action::Align, Target::Tag), 0, 0, 0);
        input.tag = {};
        input.now_us += 100000;
        expect_command(step(machine, input, Action::Follow, Target::Tag), 0, 0, -0.06);
    }

    void localization_and_freshness()
    {
        StateMachine machine({}, {}, {});
        Input input{};
        input.mark = observation(0, 1, 0, 0);
        input.tag = observation(0, 2, 0, 0.3);
        step(machine, input, Action::Follow);
        expect_state(machine, 0, 1);
        check(machine.freshness(Target::Mark) == 0 && machine.freshness(Target::Tag) == 0,
              "zero timestamp");

        // 已采纳的量测重复出现时只积分。长间隔钳制积分步长，新鲜度仍按实际时差。
        input.now_us = 100000;
        input.car_velocity.x = 0.5;
        input.tag = {};
        step(machine, input, Action::Follow);
        expect_state(machine, 0, 0.95);
        input.now_us = 500000;
        input.mark = observation(0, 5, 0, 0.1);
        input.mark.stamp_us.reset();
        input.tag.stamp_us = 450000;
        input.car_velocity = {};
        input.car_angular_velocity = 0.5;
        step(machine, input, Action::Align);
        expect_state(machine, -0.1, 0.95);
        check(near(machine.freshness(Target::Mark).value(), 0.5) &&
                  near(machine.freshness(Target::Tag).value(), 0.05),
              "independent freshness");

        // 单独的 yaw 可更新滤波值，但不能与其他帧的位置拼成校正。
        input.car_angular_velocity = 0;
        input.mark.stamp_us = input.now_us;
        input.mark.position_camera.reset();
        step(machine, input, Action::Align);
        expect_state(machine, -0.1, 0.95);
        input.now_us += 100000;
        input.mark = observation(input.now_us, 3, 0, 0);
        input.mark.rvec.reset();
        input.car_velocity.y = 0.5;
        step(machine, input, Action::Align);
        expect_state(machine, -0.1, 0.95 + 0.05 * std::sin(0.1));
        input.now_us += 100000;
        input.mark = observation(input.now_us, 1, 0.5, 0.1);
        step(machine, input, Action::Align);
        expect_state(machine, 0.075, std::cos(0.075) + 0.5 * std::sin(0.075));
    }

    void reacquisition()
    {
        StateMachine machine({}, {}, {});
        Input input{};
        input.mark = observation(0, 1, 0, 0);
        step(machine, input, Action::Align);

        check(machine.action_info().yaw_result == app::YawResult::Accepted &&
              machine.action_info().distance_valid, "missing initial yaw acceptance");
        // 前两个越门限读数都被拒收，重复、倒序量测既不计数也不清窗。
        for (int stamp : {1, 1, 2, 2, 1})
        {
            ++input.now_us;
            input.mark = observation(stamp, 2, 0, 0.4);
            step(machine, input, Action::Align);
            expect_state(machine, 0, 1);
            const auto expected = input.now_us == 1 || input.now_us == 3
                ? app::YawResult::Rejected : app::YawResult::Skipped;
            check(machine.action_info().yaw_result == expected &&
                  near(machine.action_info().yaw.value(), 0.4), "wrong yaw gate or skipped status");
        }
        // 当前时刻 5 μs，最近检出仍是 2 μs，即使该帧 yaw 被拒收。
        check(near(machine.freshness(Target::Mark).value(), 3e-6), "out-of-order detection");
        input.mark = observation(3, 2, 0, 0.4);
        expect_command(step(machine, input, Action::Align), 0, 0, 0.255);
        expect_state(machine, 0.085, 2 * std::cos(0.085));

        // 无时戳和新帧缺 yaw 都要清空重捕窗口，之后两个越门限读数仍不足以校正。
        for (bool missing_stamp : {true, false})
        {
            input.mark = observation(++input.now_us, 2, 0, 0.4);
            if (missing_stamp)
                input.mark.stamp_us.reset();
            else
                input.mark.rvec.reset();
            step(machine, input, Action::Align);
            for (int i = 0; i < 2; ++i)
            {
                input.mark = observation(++input.now_us, 2, 0, 0.4);
                step(machine, input, Action::Align);
                expect_state(machine, 0.085, 2 * std::cos(0.085));
            }
        }
    }

    void target_switch()
    {
        StateMachine machine({}, {}, {});
        Input input{};
        input.now_us = 10;
        input.mark = observation(10, 1, 0, 0);
        step(machine, input, Action::Follow);

        // TAG 的检出时刻可以推进，但旧于或等于共用滤波器最后采用时刻的量测不能校正。
        input.mark = {};
        for (int stamp : {9, 10, 11, 12})
        {
            ++input.now_us;
            input.tag = observation(stamp, 2, 0, 0.4);
            expect_command(step(machine, input, Action::Backup, Target::Tag), 0, 0, 0);
            expect_state(machine, 0, 1);
            check(!machine.action_info().distance_valid, "old MARK distance marked valid");
            check(near(machine.freshness(Target::Tag).value(), 2e-6), "TAG freshness");
        }

        // TAG 积累的两帧不能带回 MARK。切回后也不能直接用原 MARK 的 d。
        input.tag = {};
        for (int stamp : {15, 16, 17})
        {
            input.now_us = stamp;
            input.mark = observation(stamp, 1.5, 0, 0.4);
            const auto command = step(machine, input, Action::Backup);
            if (stamp < 17)
                expect_command(command, 0, 0, 0);
            else
                expect_command(command, 3 * (1.5 * std::cos(0.085) - 0.5), 0, 0.255);
        }
        input.mark = {};
        expect_command(step(machine, input, Action::Backup, Target::Tag), 0, 0, 0);
        input.tag = observation(++input.now_us, 0.4, 0, -0.085);
        expect_command(step(machine, input, Action::Backup, Target::Tag), -0.3, 0, 0);
        expect_state(machine, 0, 0.4);
    }

    void rotate()
    {
        const auto config = app::load_actions_config("config/actions_override.yaml");
        for (double speed : {0.6, -0.6, 0.0})
        {
            adapter::AdapterConfig adapter;
            adapter.scan_angular_velocity = speed;
            StateMachine machine(config, adapter, {});
            Input input{};
            const auto scan = [&]
            {
                return step(machine, input, Action::SearchRotate);
            };
            expect_command(scan(), 0, 0, speed);
            input.mark = observation(0, 1, 0, 0);
            expect_command(scan(), 0, 0, speed);

            // 搜索动作照常积分定位，扫向和边界已移到正式主程序。
            input.mark = {};
            input.now_us += 125000;
            input.car_angular_velocity = 4;
            expect_command(scan(), 0, 0, speed);
            expect_state(machine, -0.5, 1);
            input.car_angular_velocity = -6;
            input.now_us += 200000;
            expect_command(scan(), 0, 0, speed);
            expect_state(machine, 0.7, 1);

            machine.reset();
            input.mark = observation(0, 1, 0, 0);
            expect_command(scan(), 0, 0, speed);
        }
    }

    void lateral()
    {
        StateMachine machine({}, {}, {});
        Input input{};
        const auto move = [&]
        {
            return step(machine, input, Action::SearchLateral);
        };
        expect_command(move(), 0, -0.1, 0);
        input.mark = observation(0, 1, 0, 0.2);
        expect_command(move(), 0, -0.1, 0);

        // 保持首次锚定时的 0.2 rad。换向后误差从死区内累积到死区外。
        input.mark = {};
        input.car_angular_velocity = 1;
        input.now_us = 40000;
        expect_command(move(), 0, -0.1, 0);
        machine.set_search_lateral_velocity(0.25);
        input.now_us = 100000;
        expect_command(move(), 0, 0.25, -0.3);
        check(near(machine.action_info().desired.target_heading.value(), 0.2) &&
              machine.action_info().yaw_result == app::YawResult::Missing, "wrong lateral snapshot");
        step(machine, input, Action::Align);
        expect_command(move(), 0, 0.25, 0);
        input.now_us += 100000;
        expect_command(move(), 0, 0.25, -0.3);
    }

    void align()
    {
        const auto config = app::load_actions_config("config/actions_override.yaml");
        adapter::AdapterConfig adapter;
        adapter.align_target_heading = 0.125;
        StateMachine machine(config, adapter, {});
        Input input{};
        expect_command(step(machine, input, Action::Align), 0, 0, 0);
        // 误差等于死区仍纠偏。跨 ±π 时取短弧，包角后落入死区。
        input.mark = observation(0, 1, 0, 0);
        expect_command(step(machine, input, Action::Align), 0, 0, -0.375);
        adapter.align_target_heading = -3.1;
        StateMachine wrapped(config, adapter, {});
        input.mark = observation(0, 1, 0, 3.1);
        expect_command(step(wrapped, input, Action::Align), 0, 0, 0);
    }

    void backup()
    {
        adapter::AdapterConfig adapter;
        adapter.backup_target_position = {1.0, 0.4};
        adapter.backup_target_heading = 0.1;
        controller::ControllerConfig controller;
        controller.position.gain_x = 1.5;
        controller.heading.gain = 1.0;
        StateMachine machine({}, adapter, controller);
        Input input{};
        expect_command(step(machine, input, Action::Backup), 0, 0, 0);

        // 故意给非零表观速度、车速和期望 y。只按 d 调距，航向死区不影响 vx。
        input.mark = observation(0, 1.2, 0.5, 0.1);
        input.mark.velocity_camera = cv::Vec3d{1, 0, 1};
        input.car_velocity = {0.5, 0.5};
        const double d = 1.2 * std::cos(0.1) + 0.5 * std::sin(0.1);
        expect_command(step(machine, input, Action::Backup), 1.5 * (d - 1), 0, 0);
        input.mark = observation(++input.now_us, 0.6, 0, -0.06);
        expect_command(step(machine, input, Action::Backup), 1.5 * (0.6 * std::cos(0.02) - 1), 0,
                       -0.08);

        // 同目标缺测时，后退 0.05 m，按积分后的 d 继续调距和保角。
        input.mark = {};
        input.now_us += 100000;
        input.car_velocity = {-0.5, 0};
        expect_command(step(machine, input, Action::Backup), 1.5 * (0.65 * std::cos(0.02) - 1), 0,
                       -0.08);
    }

    void reset()
    {
        StateMachine machine({}, {}, {});
        Input input{};
        input.now_us = 1000000;
        input.mark = observation(input.now_us, 2, 0, 0.4);
        input.mark.velocity_camera = cv::Vec3d{1, 0, 0};
        input.tag = observation(input.now_us, 1, 0, 0);
        machine.set_search_lateral_velocity(0.2);
        step(machine, input, Action::SearchLateral);
        machine.reset();
        check(!machine.state(), "reset retained anchor");
        for (auto target : {Target::Mark, Target::Tag})
            check(!machine.freshness(target) && !machine.target_position(target) &&
                      !machine.target_velocity(target),
                  "reset retained observation");

        // 新一轮从时戳零重新锚定，旧航向、保持角和去重记录都清空，速度设置保留。
        input = {};
        input.mark = observation(0, 1, 0, -0.3);
        expect_command(step(machine, input, Action::SearchLateral), 0, 0.2, 0);
        expect_state(machine, -0.3, std::cos(0.3));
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
        {"follow and getters", follow},
        {"localization and freshness", localization_and_freshness},
        {"yaw reacquisition", reacquisition},
        {"target switch", target_switch},
        {"rotate", rotate},
        {"lateral", lateral},
        {"align", align},
        {"backup", backup},
        {"reset", reset},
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
