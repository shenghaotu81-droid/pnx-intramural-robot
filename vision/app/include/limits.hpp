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

    // 过近时沿法向退让，保留切向运动和角速度。增益为零时只禁止靠近。
    controller::Command limit_approach(controller::Command command,
                                       const std::optional<localization::State> &state,
                                       double min_distance_m, double recovery_gain);

    // 按车体系两轴上限同比例缩放 vx、vy、ω。
    controller::Command limit_velocity(controller::Command command, const AppConfig &config);

    // 在 Follow 实测帧求三量的共同缩放系数，dt_s 为视觉帧周期（s）。
    // MARK 缺速度或方位约束关闭时返回 1。
    double follow_scale(const controller::Command &command, adapter::Target target,
                        const controller::CurrentState &current, double dt_s,
                        const AppConfig &config);
} // namespace app
