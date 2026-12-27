// 动作库入口：维护观测、航向和定位状态，按调用方选定的动作和目标算速度。
#pragma once

#include "actions_config.hpp"
#include "actions_types.hpp"
#include "adapter/adapter.hpp"
#include "controller/controller.hpp"
#include "localization/localizer.hpp"

#include <cstdint>
#include <optional>

namespace app
{
    class StateMachine
    {
      public:
        // 构造时传入动作参数、适配层配置和控制器配置。
        StateMachine(const ActionsConfig &config, const adapter::AdapterConfig &adapter_config,
                     const controller::ControllerConfig &controller_config);

        // 每帧先缓存两路观测、车速和时间戳，分别更新 MARK 和 TAG 的新鲜度。
        void update(const Input &input);

        // 设置平移搜索速度（车体系 vy，m/s，向左为正）。换向时保持角不变。
        void set_search_lateral_velocity(double velocity);

        // 每帧在 update 后调用一次。只用所选目标校正定位，执行动作并返回车体系速度指令。
        // 同一量测只滤一次。同帧位置和已采纳的 yaw 齐全时校正 θ 和 d，其余帧按车速积分。
        // 正式入口的 TAG Follow 可指定刷卡目标，沿用适配后的航向和控制律。
        controller::Command tick(Action action, adapter::Target target,
                                 std::optional<controller::Vec2> tag_follow_position = std::nullopt);

        // 重新进入兑换区时调用，换目标不调。清除定位锚定、航向滤波、保持角、
        // 上帧命令、两路观测、新鲜度及去重和计时用的时戳。保留当前平移搜索速度。
        void reset();

        // 返回上次 tick 的航向量测和处理结果、距离有效性及动作期望值。
        const ActionInfo &action_info() const { return info_; }

        // 返回定位状态 θ 和 d，未锚定时为空。换目标后首次校正前，d 仍对应原参照线。
        std::optional<localization::State> state() const;

        // 距指定目标上次检出的秒数，从未检出时为空。
        std::optional<double> freshness(adapter::Target target) const;

        // 指定目标的车体系位置（m），可含 MARK 预测位置。无位置时为空。
        std::optional<controller::Vec2> target_position(adapter::Target target) const;

        // 指定目标的车体系表观速度（m/s），供投放、限幅和显示。无速度时为空。
        std::optional<controller::Vec2> target_velocity(adapter::Target target) const;

      private:
        // 只用所选目标的新量测校正定位，其余帧按本轮输入的车速积分。
        void update_localization(adapter::Target target, const controller::CurrentState &current,
                                 std::optional<std::int64_t> stamp_us);

        // 两路观测分别计时，检出和量测处理各记一个时戳。
        struct TargetHistory
        {
            std::optional<std::int64_t> last_detection_us; // 上次检出，用于计算新鲜度
            std::optional<std::int64_t> last_processed_us; // 上次处理的量测，拒收或缺 yaw 也去重
        };

        ActionsConfig config_;              // 本实例的动作参数，含当前平移搜索速度
        adapter::Adapter adapter_;          // 相机系转车体系，按目标和模式取期望状态
        controller::Controller controller_; // 两个目标共用一个航向滤波器
        localization::Localizer localizer_; // 维护 θ 和 d

        Input input_{};                              // 本帧输入
        TargetHistory mark_history_;                 // MARK 检出和去重时戳
        TargetHistory tag_history_;                  // TAG 检出和去重时戳
        std::optional<std::int64_t> previous_us_;    // 上帧时刻，首帧为空
        std::optional<adapter::Target> last_target_; // 上帧目标，切换时打断航向重捕
        ActionInfo info_{};                          // 上次 tick 的只读结果
        std::optional<double> held_heading_;         // 平移搜索保持角，rad，未锚定时为空
        controller::Command last_command_{};         // 上帧 tick 返回的速度指令
    };
} // namespace app
