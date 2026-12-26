// 正式主程序的轮次状态、阶段判断和扫描方向，仅由入口与主机测试使用。
#pragma once

#include "app_config.hpp"
#include "state_machine.hpp"

#include <chrono>
#include <optional>

namespace app
{
    // 本轮 Auto 的阶段。ExitAlignMark 起属于退出段，顺序与 step_for 的表一致。
    enum class Stage
    {
        EnterSearchMark, // 进场旋转找 MARK
        FollowMark,      // 跟随 MARK，判断投放窗口
        SearchMark,      // MARK 丢检超时或卡边，旋转重找
        ExitAlignMark,   // 投放完成，原地对正 MARK
        ExitLateralTag,  // 向右平移找 TAG
        ExitSearchTag,   // 旋转找 TAG
        ExitFollowTag,   // 跟随 TAG 到退出位置
        ExitAlignTag,    // 对正 TAG 并确认位置
        Backup           // 后退扫 RFID，等电控切出 Auto
    };

    // 投放等待独立于 MARK 的跟随和搜索，切换动作时保留。
    enum class DeliverState
    {
        WaitWindow,   // 等投放窗口连续满足
        WaitAck,      // 已发投放，等动作确认
        WaitDelivered // 已确认，等投放完成事件
    };

    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::duration<double>;

    // 一轮 Auto 的流程状态。投放等待跨 MARK 跟随和搜索保留。
    struct Round
    {
        Stage stage = Stage::EnterSearchMark;
        Clock::time_point entered;                  // 阶段开始时刻
        std::optional<Clock::time_point> sweep_start; // 锚定后开始角度界扫
        double scan_direction = 0.0;                // 上一拍扫向，+1 左转、−1 右转
        double edge_side = 0.0;                     // 卡边侧，非零时须实测回到方位界内
        bool counting_edge = false;                 // 区分 TAG 到位计数与压停计数
        bool follow_history = false;                // 上一拍最终命令可作为 Follow 滤波起点
        int settled = 0;                            // 当前条件连续满足的帧数

        bool deliverable = false;
        DeliverState delivery = DeliverState::WaitWindow;
        Clock::time_point ack_at; // 收到投放 ACK 后才开始等 Delivered
        int window_frames = 0;

        // 两个目标的跟随和旋转重找可主动退让。进场、横移、对正和后退只禁止靠近。
        double recovery_gain(const AppConfig &config) const
        {
            if (stage == Stage::FollowMark || stage == Stage::SearchMark ||
                stage == Stage::ExitFollowTag || stage == Stage::ExitSearchTag)
                return config.approach_recovery_gain;
            return 0.0;
        }

        void clear_counts()
        {
            settled = 0;
            window_frames = 0;
            counting_edge = false;
        }

        void enter(Stage next, Clock::time_point now, double edge = 0.0)
        {
            stage = next;
            entered = now;
            sweep_start.reset();
            scan_direction = edge;
            edge_side = edge;
            follow_history = false;
            clear_counts();
        }
    };

    // 丢检及横移超时在本帧 tick 前处理。
    void check_timeout(Round &round, const StateMachine &actions, Clock::time_point now,
                       const AppConfig &config);

    // 未锚定按时间扫。普通搜索沿用动作库，第三层和卡边搜索由 Round 持有方向。
    double scan_omega(Round &round, double omega, std::optional<double> heading,
                      Clock::time_point now, const AppConfig &config,
                      const ActionsConfig &actions);

    // MARK 的几何和速度条件同时供投放窗口与卡边判定使用。
    bool mark_in_place(const controller::CurrentState &current, const AppConfig &config,
                       const adapter::AdapterConfig &adapter);

    // tick 后累计连续帧，转移在下一帧执行。edge_stop 表示方位约束压停了退让以外的运动。
    void confirm_stage(Round &round, bool measured, bool aligned, bool edge_stop,
                       const controller::CurrentState &current, Clock::time_point now,
                       const AppConfig &config, const adapter::AdapterConfig &adapter);
} // namespace app
