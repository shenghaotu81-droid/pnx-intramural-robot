// YawFilter 在门控 EMA 上处理持续一致的越门限量测。
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "controller/config.hpp"

namespace controller
{
    class YawFilter
    {
      public:
        explicit YawFilter(const YawFilterConfig &config);

        // update 接收原始 yaw 及可选的量测时戳，返回本次平滑值。
        double update(double raw_yaw, std::optional<std::int64_t> measurement_us = std::nullopt);

        // 缺测会打断重捕窗口，航向估计与最后采用的量测时刻继续保持。
        void miss_measurement();

        // reset 清空估计、重捕窗口和量测时刻，下一次有效量测重新初始化。
        void reset();

        // 返回当前平滑值（rad）。初始化前和 reset() 后返回 0。
        double smoothed_yaw() const;

        // 时刻使用调用方的单调时钟和微秒单位，未采用量测或该量测未带时戳时为空。
        std::optional<std::int64_t> last_accepted_yaw_us() const;

      private:
        YawFilterConfig config_;
        double smoothed_yaw_ = 0.0;
        bool initialized_ = false;
        std::array<double, 3> pending_yaws_{};
        std::size_t pending_count_ = 0;
        std::optional<std::int64_t> last_accepted_yaw_us_;
    };

    double wrap_angle(double angle); // 返回 [-π, π] 内的包角。

} // namespace controller
