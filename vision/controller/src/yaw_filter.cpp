// 航向滤波实现门控 EMA 和有界重捕。
#include "controller/yaw_filter.hpp"

#include <algorithm>
#include <cmath>

namespace controller
{
    YawFilter::YawFilter(const YawFilterConfig &config) : config_(config)
    {
    }

    // yaw 从车体系 +x 轴起算，逆时针为正，正 yaw 朝车左偏。
    double YawFilter::update(double raw_yaw, std::optional<std::int64_t> measurement_us)
    {
        if (!initialized_)
        {
            smoothed_yaw_ = raw_yaw;
            initialized_ = true;
        }
        else
        {
            double delta = wrap_angle(raw_yaw - smoothed_yaw_);
            if (std::abs(delta) > config_.gate_threshold)
            {
                // 新样本先与整个窗口比较，走散时以本帧重新起计。
                for (std::size_t i = 0; i < pending_count_; ++i)
                    if (std::abs(wrap_angle(raw_yaw - pending_yaws_[i])) > config_.reacquire_spread_rad)
                    {
                        pending_count_ = 0;
                        break;
                    }

                if (pending_count_ == pending_yaws_.size())
                {
                    std::copy(pending_yaws_.begin() + 1, pending_yaws_.end(), pending_yaws_.begin());
                    --pending_count_;
                }
                pending_yaws_[pending_count_++] = raw_yaw;
                if (pending_count_ < pending_yaws_.size())
                    return smoothed_yaw_;

                // 确认后将 EMA 的误差限到门限，单步幅度为 alpha 乘门限。
                delta = std::copysign(config_.gate_threshold, delta);
            }
            else
                pending_count_ = 0;

            smoothed_yaw_ = wrap_angle(smoothed_yaw_ + config_.alpha * delta);
        }

        last_accepted_yaw_us_ = measurement_us;
        return smoothed_yaw_;
    }

    void YawFilter::miss_measurement()
    {
        pending_count_ = 0;
    }

    void YawFilter::reset()
    {
        initialized_ = false;
        smoothed_yaw_ = 0.0;
        pending_count_ = 0;
        last_accepted_yaw_us_.reset();
    }

    double YawFilter::smoothed_yaw() const
    {
        return smoothed_yaw_;
    }

    std::optional<std::int64_t> YawFilter::last_accepted_yaw_us() const
    {
        return last_accepted_yaw_us_;
    }

    double wrap_angle(double angle)
    {
        while (angle > M_PI)
            angle -= 2 * M_PI;
        while (angle < -M_PI)
            angle += 2 * M_PI;
        return angle;
    }

} // namespace controller
