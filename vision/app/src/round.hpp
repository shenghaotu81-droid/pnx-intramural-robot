// 正式主程序的轮次状态、阶段判断和扫描方向，仅由入口与主机测试使用。
#pragma once

#include "app_config.hpp"
#include "deliver_window.hpp"
#include "state_machine.hpp"

#include <chrono>
#include <optional>

namespace app
{
    // 本轮 Auto 的阶段。ExitAlignMark 起属于退出段，顺序与 step_for 的表一致。
    enum class Stage
    {
        EnterDriveMark,  // 进场定时直行
        EnterSearchMark, // 进场旋转找 MARK
        FollowMark,      // 跟随 MARK，判断投放窗口
        SearchMark,      // MARK 丢检超时或卡边，旋转重找
        RealignMark,     // MARK 单侧扫完后回到正向
        LateralSearchMark, // 保角横扫，到端点后返回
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

    // 当帧实际采用的搜索范围。
    enum class SearchZone { None, Opening, Half, Full, Lateral };

    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::duration<double>;

    // 以进入 Auto 的车头为零角。车速投到固定坐标系后累加。
    struct Odometry
    {
        controller::Vec2 position{};
        double yaw{};

        void update(controller::Vec2 velocity, double omega, double dt);
        controller::Vec2 world_point(controller::Vec2 p) const;
        controller::Vec2 body_point(controller::Vec2 p) const;
    };

    struct MarkSearch
    {
        double heading{}, side{}; // 转正目标和首次选择的丢失侧
        double turn_start{};       // 本次旋转起角，用来限制堵转时间
        controller::Vec2 origin{}; // 横扫起点
        bool returning{};
    };

    enum class RfidLeg { Approach, Wait, Back, Forward, LongCenter, Right, Left, LatCenter };

    // 一轮 Auto 的流程状态。投放等待跨 MARK 跟随和搜索保留。
    struct Round
    {
        Stage stage = Stage::EnterSearchMark;
        SearchZone zone = SearchZone::None;           // 搜索动作选定的范围
        Clock::time_point entered;                    // 阶段开始时刻
        std::optional<Clock::time_point> sweep_start; // 开始小范围摆扫的时刻
        Clock::time_point scan_at;                    // 未锚定重找时上一拍扫转时刻
        Clock::duration scan_time{};                  // 未锚定重找累计有效转动时间，右转为正
        double scan_direction = 0.0;                  // +1 左转、−1 右转
        double last_side = 0.0;                       // 实测丢失侧，+1 左、−1 右、0 未知
        double edge_side = 0.0;                       // 卡边侧，非零时须实测回到方位界内
        Odometry odom;
        std::optional<MarkSearch> mark_search;
        std::optional<controller::Vec2> tag_point; // 最近一次 TAG 实测的固定坐标
        double held_yaw{}; // 直行、退出横移和 RFID 保角
        RfidLeg rfid_leg = RfidLeg::Approach;
        Clock::time_point rfid_wait{};
        bool counting_edge = false;                   // 区分 TAG 到位计数与压停计数
        bool follow_history = false;                  // 上一拍最终命令可作为 Follow 滤波起点
        int settled = 0;                              // 当前条件连续满足的帧数

        bool deliverable = false;
        DeliverState delivery = DeliverState::WaitWindow;
        Clock::time_point ack_at; // 收到投放 ACK 后才开始等 Delivered
        int window_frames = 0;

        // 两个目标的跟随和旋转重找可主动退让。进场、横移、对正和后退只禁止靠近。
        bool active_recovery() const
        {
            return stage == Stage::FollowMark ||
                   stage == Stage::ExitFollowTag || stage == Stage::ExitSearchTag;
        }

        // 满帧时由调用方先保存本拍计数，再清零并尝试首发。
        bool count_window(bool measured, const DeliverWindow &window)
        {
            const bool ready = measured && delivery == DeliverState::WaitWindow &&
                               deliverable && window.in_place();
            window_frames = ready ? window_frames + 1 : 0;
            return ready;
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
            zone = next == Stage::ExitLateralTag ? SearchZone::Lateral : SearchZone::None;
            entered = now;
            sweep_start.reset();
            scan_time = {};
            scan_direction = 0.0;
            if (next == Stage::SearchMark)
                mark_search.reset();
            if (next == Stage::ExitLateralTag || next == Stage::Backup)
                held_yaw = odom.yaw;
            if (next == Stage::ExitLateralTag)
                last_side = 0.0; // 切到 TAG，横移超时直接扫全区。
            edge_side = edge;
            follow_history = false;
            clear_counts();
        }
    };

    // 每轮 Auto 从直行或开局搜索开始。直行期限从进入 Auto 算起。
    void start_round(Round &round, Clock::time_point now, const AppConfig &config);
    Clock::time_point enter_drive_deadline(const Round &round, const AppConfig &config);
    void finish_enter_drive(Round &round, Clock::time_point now, const AppConfig &config);

    // 丢检及横移超时在本帧 tick 前处理。
    void check_timeout(Round &round, const StateMachine &actions, Clock::time_point now,
                       const AppConfig &config);

    // 只记录本帧实测。进入摆扫后固定本次丢失侧。
    void record_side(Round &round, bool measured, const controller::CurrentState &current,
                     const AppConfig &config);

    // 开局和 TAG 搜索沿用原来的扫描方式。
    double scan_omega(Round &round, double opening_omega, std::optional<double> heading,
                      Clock::time_point now, const AppConfig &config);

    bool is_mark_search(Stage stage);
    double hold_heading(const controller::Controller &controller, double yaw, double goal);
    controller::Command search_mark(Round &round, std::optional<double> theta, Clock::time_point now,
                                    const AppConfig &config, const controller::Controller &controller);

    // 退出定位使用同一 TAG 参照，缺测期间由本轮里程推算位置。
    controller::Command rfid_command(Round &round, controller::Vec2 center, Clock::time_point now,
                                     const AppConfig &config, const controller::Controller &controller,
                                     controller::CurrentState &current,
                                     controller::DesiredState &desired);

    // tick 后累计连续帧，转移在下一帧执行。edge_stop 表示方位约束压停了退让以外的运动。
    void confirm_stage(Round &round, bool measured, bool aligned, bool edge_stop,
                       const DeliverWindow &window, const controller::CurrentState &current,
                       Clock::time_point now, const AppConfig &config,
                       const adapter::AdapterConfig &adapter);
} // namespace app
