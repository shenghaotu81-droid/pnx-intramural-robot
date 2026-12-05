// 从工作图分割白片，只提取外轮廓。
#include "geometry/geometry_observation.hpp"
#include <utility>
#include <opencv2/imgproc.hpp>

namespace mark::detector
{
    std::vector<WhiteComponent> extract_white_components(const PreparedFrame &frame,
                                                         const GeometryConfig &config, cv::Mat &binary)
    {
        cv::threshold(frame.image_, binary, config.white_threshold_, 255, cv::THRESH_BINARY);

        std::vector<std::vector<cv::Point>> contours;

        // 粗匹配只需要外轮廓的折线端点。
        cv::findContours(binary, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

        std::vector<WhiteComponent> components;
        components.reserve(contours.size());
        for (auto &contour : contours)
        {
            // 保存轴对齐外接矩形。右、下坐标为开边界。
            const auto box = cv::boundingRect(contour);

            // 接触工作图边缘的白片可能不完整。
            const bool touches_border = box.x <= 0 || box.y <= 0 ||
                                        box.br().x >= frame.image_.cols ||
                                        box.br().y >= frame.image_.rows;
            components.push_back({std::move(contour), box, touches_border});
        }
        return components;
    }
}
