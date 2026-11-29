// 消息类型：VelocityCommand、Action、Ack、Mode、Event、VelocityFeedback、ModeChanged、EventReported、ActionAcked、ActionFailed、Message
// 串口消息类型
// VelocityCommand + Action + Ack + Mode + Event + VelocityFeedback + Message
#pragma once

#include <cstdint>
#include <variant>

namespace serial
{
    // 0x0001 速度指令（视觉 → 控制）。车体系（x 前、y 左、z 上），ω 逆时针为正。
    struct VelocityCommand
    {
        double vx;    // m/s
        double vy;    // m/s
        double omega; // rad/s
    };

    // 0x0002 动作指令（视觉 → 控制）。payload 就是这一个字节。
    enum class Action : uint8_t
    {
        Deliver = 1, // 投放
        Stop = 2,    // 立即停止移动
    };

    // 0x0003 / 0x0012 ACK。cmd_id 是被确认消息的 cmd_id，ack_seq 是它的 seq。
    // 库内用（0x0003 由库自动回，0x0012 由库内部匹配），app 不直接发。
    struct Ack
    {
        uint16_t cmd_id;
        uint8_t ack_seq;
    };

    // 0x0011 模式切换（控制 → 视觉）。
    enum class Mode : uint8_t
    {
        Manual = 0, // 手动
        Auto = 1,   // 进入自动（RFID 触发）
        Fault = 2,  // 控制故障
    };

    // 0x0013 事件上报（控制 → 视觉）。
    enum class Event : uint8_t
    {
        Deliverable = 1,   // 已夹住可投放
        CannotDeliver = 2, // 不能投放
        Delivered = 3,     // 投放完成
    };

    // 0x0014 速度反馈（控制 → 视觉）。已换算：vx、vy ×0.0001 → m/s，ω ×0.001 → rad/s。
    struct VelocityFeedback
    {
        double vx;    // m/s，编码器实测
        double vy;    // m/s，编码器实测
        double omega; // rad/s，编码器实测，逆时针为正
    };

    // poll() 返回的消息（一个口子）。
    struct ModeChanged
    {
        Mode mode;
    };

    struct EventReported
    {
        Event event;
    };

    struct ActionAcked
    {
        Action action;
    };

    struct ActionFailed
    {
        Action action;
    };

    using Message =
        std::variant<ModeChanged, EventReported, VelocityFeedback, ActionAcked, ActionFailed>;

} // namespace serial
