// 动作库的动作类型、单个目标的观测和每帧输入。
#pragma once

#include "controller/types.hpp"

#include <cstdint>
#include <optional>

#include <opencv2/core.hpp>

namespace app
{
    // 每帧由调用方选一个动作，目标另传 adapter::Target。
    enum class Action
    {
        Follow,        // 边走边对
        SearchRotate,  // 原地转动搜索
        SearchLateral, // 横向平移搜索
        Align,         // 原地对准
        Backup         // 纵向调距并保角
    };

    // 本帧 yaw 的处理结果。重复或过旧的量测未送滤波器。
    enum class YawResult { Missing, Skipped, Rejected, Accepted };

    // tick 的只读结果，保留当帧的输入和动作实际采用的期望值。
    struct ActionInfo
    {
        std::optional<double> yaw;                  // 滤波前的车体系航向，rad
        YawResult yaw_result = YawResult::Missing; // 本帧航向处理结果
        bool distance_valid = false;               // d 已切到本目标参照线
        controller::DesiredState desired{};        // 横移时含保持角
    };

    // 单个目标的相机系观测。预测或沿用旧位置时不更新检出时刻。
    struct TargetObservation
    {
        std::optional<cv::Vec3d> position_camera; // 目标位置，m
        std::optional<cv::Vec3d> velocity_camera; // 目标表观速度，m/s，TAG 无
        std::optional<cv::Vec3d> rvec;            // 目标姿态旋转向量
        std::optional<std::int64_t> stamp_us;     // 检出时刻，单调微秒，无检出时为空
    };

    // 车速由调用方提供，优先用本帧最新反馈，无反馈时用上帧最终命令，命令过期后用零速。
    struct Input
    {
        TargetObservation mark;        // MARK 观测
        TargetObservation tag;         // TAG 观测
        controller::Vec2 car_velocity; // 车速，车体系，m/s
        double car_angular_velocity;   // 车角速度，车体系，rad/s
        std::int64_t now_us;           // 当前时刻，与 stamp_us 同一单调时钟，微秒
    };
} // namespace app
