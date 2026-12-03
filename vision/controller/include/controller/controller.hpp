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

        // 计算本帧速度指令，航向量测时戳使用调用方的单调微秒时钟。
        /* 控制器按以下顺序更新。
        1. 使用本帧 target_heading 更新滤波器，缺 yaw 时打断重捕窗口。
        2. 算前馈（有表观速度：表观 + ω×p + 车速（ω×p = ω·(-p.y, p.x)）；TAG 没表观速度，前馈就是 0）。
        3. 位置 P + 前馈（期望位置和实测位置都有）。
        4. 航向 P（期望朝向和平滑后的 yaw 都有）；search 时期望角速度直接输出。
        5. 组 Command 返回。
        */
        Command update(const CurrentState &current, const DesiredState &desired,
                       std::optional<std::int64_t> heading_measurement_us = std::nullopt);

        // 返回滤波器最后采用的 yaw 量测时刻，尚无可用时戳时为空。
        std::optional<std::int64_t> last_accepted_yaw_us() const;

        // reset 在 G3 切状态或丢目标时清空航向滤波器。
        // 将来加入积分项时也在此清空积分器。
        void reset();

      private:
        ControllerConfig config_;
        YawFilter yaw_filter_;
    };

} // namespace controller
