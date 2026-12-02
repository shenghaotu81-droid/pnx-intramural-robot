#pragma once
#include "vision/types/prepared_frame_types.hpp"
#include "vision/types/corner_types.hpp"
#include <limits>
#include <string>

namespace mark::detector
{
    // at_corner 的返回结果
    struct OriginalContourResult
    {
        // 指向找到的轮廓的指针，没找到就是 nullptr
        // 用指针而不是拷一份，是因为轮廓就存在 index 自己的 contours_ 里，直接指过去就行
        const std::vector<cv::Point> *contour_{nullptr};
        // 这条轮廓在 contours_ 里的下标，默认是 size_t 的最大值，当“没有”用的哨兵
        // std::numeric_limits<size_t>::max()：返回 size_t 类型的最大值
        size_t component_id_{std::numeric_limits<size_t>::max()};
        // 成功时为空，失败时填诊断字符串（比如找不到轮廓、轮廓被截断）
        std::string reason_;
    };

    // 每个粗四边形新建一次 ROI 轮廓索引。返回的 contour_ 指针在该索引存活期间有效。
    // 直接按粗角查原图轮廓；不缓存跨帧、不访问部件模型。
    class OriginalContourIndex
    {
      public:
        // 构造时在粗四角外扩的 ROI 内分割灰度原图。
        OriginalContourIndex(const PreparedFrame &, const CornerPoints &, int margin_px, cv::Mat &roi_buffer);
        // 核心查询：给一个角点（原图坐标），返回离它最近的原图轮廓
        OriginalContourResult at_corner(cv::Point2d) const;

      private:
        cv::Rect roi_;
        std::vector<std::vector<cv::Point>> contours_; // ROI 内轮廓，坐标已还原到原图。
    };
}
