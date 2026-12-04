// 把匹配得到的粗四边形转成原图上的检测角点。
#include "pipeline/decode_stage.hpp"
#include "preprocess/preprocess.hpp"
#include "geometry/geometry_observation.hpp"
#include "corners/corner_edge_fit.hpp"
#include "corners/corner_observation.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <opencv2/imgproc.hpp>

namespace mark::detector
{
    namespace
    {
        bool supports_edge(const std::vector<cv::Point> &contour, const cv::Vec4d &line,
                           cv::Point2d inside, cv::Point2d allowance)
        {
            const cv::Point2d point(line[2], line[3]), direction(line[0], line[1]);
            const double sign = direction.cross(inside - point) > 0 ? 1.0 : -1.0;
            // 朝外的轮廓极值应落在边线的法向容差内。
            double outer = std::numeric_limits<double>::infinity();
            for (auto p : contour)
                outer = std::min(outer, sign * direction.cross(cv::Point2d(p) - point));
            return std::abs(outer) <= std::hypot(direction.y * allowance.x, direction.x * allowance.y);
        }
    }

    // 四个物理角必须来自不同的原图轮廓。
    CornerResolution resolve_observed_corners(const CornerPoints &physical, const OriginalContourIndex &index,
                                              cv::Point2d allowance)
    {
        CornerPoints measured;
        std::set<size_t> used;
        std::array<std::optional<FittedCorner>, 4> fitted;

        // 先精修长 L，P1 使用 P0 和 P2 已有的相邻外边。
        for (size_t i : {0, 2, 3, 1})
        {
            auto anchor = physical[i];
            auto source = index.at_corner(anchor);
            bool reselected = false;
            if (i == 1 && fitted[0] && fitted[2])
            {
                const auto &top = fitted[0]->edges_[1], &right = fitted[2]->edges_[0];
                const auto supports_both = [&](const OriginalContourResult &piece)
                {
                    return piece.contour_ && supports_edge(*piece.contour_, top, physical[2], allowance) &&
                           supports_edge(*piece.contour_, right, physical[0], allowance);
                };
                // 旧角片任一边超限才查交点处的角片，两边都合格才能改选。
                if (!supports_both(source))
                {
                    const cv::Point2d a(top[2], top[3]), b(right[2], right[3]);
                    const cv::Point2d v(top[0], top[1]), w(right[0], right[1]);
                    const auto predicted = a + v * ((b - a).cross(w) / v.cross(w));
                    if (std::isfinite(predicted.x) && std::isfinite(predicted.y))
                    {
                        auto picked = index.at_corner(predicted);
                        if (picked.component_id_ != source.component_id_ && !used.count(picked.component_id_) &&
                            supports_both(picked))
                        {
                            source = std::move(picked);
                            anchor = predicted;
                            reselected = true;
                        }
                    }
                }
            }
            if (!source.contour_)
                return {{}, source.reason_};

            if (!used.insert(source.component_id_).second)
                return {{}, "REUSED_CORNER_COMPONENT"};

            std::string reason_;

            auto &corner = fitted[i];
            corner = fit_observed_corner(*source.contour_, anchor, {physical[(i + 3) % 4], physical[(i + 1) % 4]}, reason_);
            if (!corner && (reason_ != "NO_LINE_SUPPORT" || reselected))
                return {{}, reason_};

            if (i == 1 && corner)
            {
                const auto box = cv::boundingRect(*source.contour_);
                const auto &p = corner->point_;
                const auto x = std::max(box.x - 0.5 - p.x, p.x - (box.br().x - 0.5));
                const auto y = std::max(box.y - 0.5 - p.y, p.y - (box.br().y - 0.5));
                // 短 M 的外推交点须落在角片像素覆盖范围及余量内。
                if (x > allowance.x || y > allowance.y)
                {
                    if (reselected || cv::pointPolygonTest(*source.contour_, anchor, true) < -std::sqrt(2.0))
                        return {{}, "NO_SUPPORTED_SHORT_CORNER"};
                    corner.reset();
                }
            }

            // 已找到完整角片但直线支持不足时，沿用原有的单角规则。
            measured[i] = corner ? corner->point_ : anchor;
        }

        return {measured, {}};
    }

    std::optional<Detection> publish_float_detection(const CornerPoints &points, cv::Size size, const CornerConfig &config, std::string &reason_)
    {
        // 先把角点舍入到 float，再升回 double 检查实际要发布的值。
        CornerPoints rounded;
        for (size_t i = 0; i < 4; ++i)

            rounded[i] = cv::Point2f(points[i]);

        // 在舍入后的输入轮廓上复核凸性，再转成屏幕顺序。
        auto ordered = order_screen_corners(rounded, reason_);
        if (!ordered)
            return {};

        Detection d;
        // 下游通过 orientation_ 从屏幕顺序恢复物理角顺序。
        d.orientation_ = config.physical_to_screen_;

        for (size_t i = 0; i < 4; ++i)
        {
            auto p = (*ordered)[i];
            if (p.x < 0 || p.y < 0 || p.x >= size.width || p.y >= size.height)
            {
                reason_ = "CORNER_OUT_OF_IMAGE";
                return {};
            }
            // 写回已按 float 舍入并检查过的坐标。
            d.corners_[i] = cv::Point2f(p);
        }

        return d;
    }

    FrameResult decode_stage(const PreparedFrame &frame, const std::vector<MatchQuad> &matches,
                             const CornerConfig &config, cv::Mat &roi_buffer, double epsilon)
    {
        FrameResult result;
        result.status_ = Status::NOT_DETECTED;
        const cv::Point2d allowance(epsilon / frame.scale_x_, epsilon / frame.scale_y_);

        // 逐个匹配尝试。失败时记录原因，再继续下一个匹配。
        for (const auto &match:matches)
        {
            std::string reason_;
            auto screen = order_screen_corners(match, reason_);
            if (!screen)
            {
                result.diagnostics_.push_back(reason_);
                continue;
            }

            CornerPoints physical;
            for (size_t p = 0; p < 4; ++p)
                physical[p] = (*screen)[config.physical_to_screen_[p]];

            const OriginalContourIndex index(frame, physical, config.roi_margin_px_, roi_buffer);
            auto measured = resolve_observed_corners(physical, index, allowance);
            if (!measured.corners_)
            {
                result.diagnostics_.push_back(measured.reason_);
                continue;
            }

            auto d = publish_float_detection(*measured.corners_, frame.original_image_.size(), config, reason_);
            if (d)
                result.detections_.push_back(*d);
            else
                result.diagnostics_.push_back(reason_);
        }

        if (!result.detections_.empty())
            result.status_ = Status::DETECTED;
        return result;
    }

    FrameResult run_decode_pipeline(const FrameInput &input, const DetectorConfig &config,
                                    cv::Mat &work_binary, cv::Mat &layout, cv::Mat &roi_buffer)
    {
        auto frame = preprocess(input, config.preprocess_);
        auto components = extract_white_components(frame, config.geometry_, work_binary);
        return decode_stage(frame, match_quads(frame, components, config.geometry_, layout), config.corner_, roi_buffer,
                            config.geometry_.approximation_epsilon_);
    }
}
