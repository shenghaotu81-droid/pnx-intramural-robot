// 主程序速度处理：Follow 平滑、近距法向投影、统一限速和方位缩放。
#pragma once

#include "adapter/types.hpp"
#include "app_config.hpp"
#include "controller/types.hpp"
#include "localization/localizer.hpp"

#include <optional>

namespace app
{
    // 对三量用同一低通系数。previous 为上一帧最终命令，重新起滤时传零。
    controller::Command smooth_follow(controller::Command command,
                                      const controller::Command &previous, double dt_s,
                                      double tau_s);

    // 退让单独保留，方位缩放只作用于剩余的三轴运动。
    struct LimitedCommand
    {
        controller::Command motion; // 去掉预留退速后的平移和转动
        controller::Vec2 recovery;  // 沿参照线法向退让的速度，m/s

        // 按方位系数缩放剩余运动，再合入预留退速。
        controller::Command scaled(double scale) const;
    };

    // 主动退让按命令和车速中更快的法向接近分量预测。其余阶段只看当前距离，
    // 过近时禁止继续靠近。保留切向运动和更快的退离。
    LimitedCommand limit_approach(controller::Command command,
                                  const std::optional<localization::State> &state,
                                  controller::Vec2 car_velocity, bool active_recovery,
                                  const AppConfig &config);

    // 先限制退速，再按两轴剩余的速度余量同比缩放其余三量。
    LimitedCommand limit_velocity(LimitedCommand command, const AppConfig &config);

    // 实测 Follow 预测计入退速。配置时长为零时用视觉帧周期 dt_s（s）。
    // MARK 缺速度或方位约束关闭时返回 1。
    double follow_scale(const LimitedCommand &command, adapter::Target target,
                        const controller::CurrentState &current, double dt_s,
                        const AppConfig &config);
} // namespace app
