#pragma once
#include "vision/types/corner_types.hpp"
#include <vector>

namespace mark::detector
{
    struct FittedCorner
    {
        cv::Point2d point_;
        std::array<cv::Vec4d, 2> edges_;
    };

    // 单一真实轮廓，每边恰一次 L2，返回按指导方向排列的边线及其交点。
    std::optional<FittedCorner> fit_observed_corner(const std::vector<cv::Point> &, cv::Point2d,
                                                     const std::array<cv::Point2d, 2> &adjacent,
                                                     std::string &reason_);
}
