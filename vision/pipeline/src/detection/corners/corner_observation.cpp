// 读取粗角附近的原图外轮廓，用于精修。
#include "corners/corner_observation.hpp"
#include <algorithm>
#include <cmath>
#include <opencv2/imgproc.hpp>

namespace mark::detector
{
    OriginalContourIndex::OriginalContourIndex(const PreparedFrame &frame,
                                               const CornerPoints &rough, int margin_px, cv::Mat &roi_buffer)
    {
        std::array<cv::Point2f, 4> points;
        std::copy(rough.begin(), rough.end(), points.begin());
        // 粗角已换算到原图坐标，外扩后与原图求交，允许候选靠近画边。
        const auto bounds = cv::boundingRect(points);
        roi_ = (bounds + cv::Size(2 * margin_px, 2 * margin_px) - cv::Point(margin_px, margin_px))
               & cv::Rect(cv::Point(), frame.original_image_.size());

        // 同一候选的四角共用一次 ROI 分割。
        // 底层按原图尺寸复用，当前候选只使用连续存放的 ROI 大小。
        roi_buffer.create(frame.original_image_.size(), CV_8UC1);
        cv::Mat mask(roi_.size(), CV_8UC1, roi_buffer.data);
        cv::threshold(frame.original_image_(roi_), mask, frame.original_white_threshold_, 255, cv::THRESH_BINARY);

        // 保留逐点轮廓供连续边支持和固定索引切线窗使用；offset 直接还原原图坐标。
        cv::findContours(mask, contours_, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_NONE, roi_.tl());
    }

    OriginalContourResult OriginalContourIndex::at_corner(cv::Point2d corner) const
    {
        OriginalContourResult result;
        double best = INFINITY;

        // 按点到轮廓的绝对距离找最近角片。
        for (size_t i = 0; i < contours_.size(); ++i)
        {
            if (contours_[i].size() < 3)
                continue;

            const double distance = std::abs(cv::pointPolygonTest(contours_[i], corner, true));

            if (distance < best)
            {
                best = distance;
                result.component_id_ = i;
                result.contour_ = &contours_[i];
            }
        }

        if (!result.contour_)
            result.reason_ = "MISSING_ORIGINAL_SUPPORT";

        if (result.contour_)
        {
            // 触及 ROI 边缘的角片可能被截断，不能用作完整支持。
            const auto last = roi_.br() - cv::Point(1, 1);
            for (auto p : *result.contour_)
                if (p.x == roi_.x || p.y == roi_.y || p.x == last.x || p.y == last.y)
                {
                    result.contour_ = nullptr;
                    result.reason_ = "TRUNCATED_ORIGINAL_SUPPORT";
                    break;
                }
        }

        return result;
    }
}
