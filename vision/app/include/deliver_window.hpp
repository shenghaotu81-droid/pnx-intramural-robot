// MARK 单帧投放窗口。实测资格、等待状态和连续计数由主程序判断。
#pragma once

#include "adapter/config.hpp"
#include "app_config.hpp"

#include <optional>

namespace app
{
    // 各项独立判断。缺输入时对应结果为空，窗口不成立。
    struct DeliverWindow
    {
        std::optional<controller::Vec2> error; // 当前位置减期望位置，m
        std::optional<double> heading_error;   // θ 减期望航向并包角，rad
        std::optional<double> speed;           // 表观速度模长，m/s
        std::optional<bool> x_ok, y_ok, heading_ok, speed_ok;

        // 卡边只看到位条件，不要求电控可投。
        bool in_place() const
        {
            return x_ok == true && y_ok == true && heading_ok == true && speed_ok == true;
        }
    };

    // 位置与航向含容差边界，表观速度严格小于阈值。
    DeliverWindow in_deliver_window(const controller::CurrentState &current,
                                    const adapter::AdapterConfig &adapter, const AppConfig &config);
} // namespace app
