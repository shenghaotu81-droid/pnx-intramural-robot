// Controller 根据当前状态和期望状态计算速度指令。
#pragma once

#include <cstdint>
#include <optional>

#include "controller/config.hpp"
#include "controller/yaw_filter.hpp"
#include "controller/types.hpp"

namespace controller
{
    class Controller
    {
      public:
        explicit Controller(const ControllerConfig &config);

        // 先用 update_yaw 滤波，再将平滑 yaw 传给 compute，返回本帧速度指令。
        /* 控制器按以下顺序更新。
        1. 使用本帧 target_heading 更新滤波器，缺 yaw 时打断重捕窗口。
        2. 算前馈（有表观速度：表观 + ω×p + 车速（ω×p = ω·(-p.y, p.x)）；TAG 没表观速度，前馈就是 0）。
        3. 位置 P + 前馈（期望位置和实测位置都有）。
        4. 有期望朝向时，用当前平滑 yaw 算航向 P。指定期望角速度时直接输出该值。
        5. 组 Command 返回。
        */
        Command update(const CurrentState &current, const DesiredState &desired,
                       std::optional<std::int64_t> heading_measurement_us = std::nullopt);

        // 只更新航向滤波器，返回平滑 yaw（rad）。量测时戳使用调用方的单调微秒时钟。
        // 缺测时传 std::nullopt，打断重捕窗口，保留平滑值和最后采用时刻。
        double update_yaw(std::optional<double> raw_yaw,
                          std::optional<std::int64_t> heading_measurement_us = std::nullopt);

        // 用传入的当前朝向 heading（车体系，rad）算速度，不读 current.target_heading，不更新滤波器。
        Command compute(const CurrentState &current, const DesiredState &desired, double heading) const;

        // 返回最后采用的 yaw 量测时刻。尚未采用量测或该次量测未带时戳时为空。
        std::optional<std::int64_t> last_accepted_yaw_us() const;

        // 只读当前平滑 yaw（rad），正对为 0，俯视逆时针为正。
        // 首次采用量测前及 reset() 后为 0，拒收或缺测时保持上次估计。
        double smoothed_yaw() const;

        // G3 可在切状态或丢目标时调用 reset()，清空航向估计、重捕窗口和量测时刻。
        // 将来加入积分项时也在此清空积分器。
        void reset();

      private:
        ControllerConfig config_;
        YawFilter yaw_filter_;
    };

} // namespace controller
