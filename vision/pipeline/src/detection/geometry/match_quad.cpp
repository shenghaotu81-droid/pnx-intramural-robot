// 用白片组提出四边形，在归一灰度图上匹配三 L 一短 M。
#include "geometry/match_quad.hpp"
#include "vision/types/corner_types.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <opencv2/imgproc.hpp>

namespace mark::detector
{
    namespace
    {
        // 按原探针顺序取组凸包的第一个四边形。
        constexpr std::array<double, 6> approximation_scales{1.0, 0.5, 0.75, 1.25, 1.5, 2.0};

        struct GrayRegion
        {
            double mean_, variance_;
        };

        // 所有亮暗区域对共用同一条判据，尺度由这对区域的灰度起伏给出。
        bool brighter_than(const GrayRegion &light, const GrayRegion &dark)
        {
            return light.mean_ - dark.mean_ > std::sqrt(light.variance_ + dark.variance_);
        }

        bool verify_layout(const cv::Mat &work_gray, const CornerPoints &quad, cv::Mat &layout)
        {
            std::string reason;
            const auto ordered = order_screen_corners(quad, reason);
            if (!ordered)
                return false;

            // 80 mm 的结构边长映射为 0–80 的坐标，保留两端像素。
            constexpr int span = 80;
            constexpr int size = span + 1;
            const std::array<cv::Point2f, 4> plane{{{0, 0}, {span, 0}, {span, span}, {0, span}}};
            const std::array<cv::Point2f, 4> source{(*ordered)[0], (*ordered)[1], (*ordered)[2], (*ordered)[3]};
            const auto transform = cv::getPerspectiveTransform(source.data(), plane.data());
            cv::warpPerspective(work_gray, layout, transform, {size, size}, cv::INTER_LINEAR);

            std::array<bool, 4> long_corner, short_corner;
            for (size_t i = 0; i < 4; ++i)
            {
                // 同一组区域沿各角的两条内向边取样，Mat 子区只借用像素。
                const auto sample = [&](cv::Rect region)
                {
                    if (i == 1 || i == 2)
                        region.x = size - region.x - region.width;
                    if (i == 2 || i == 3)
                        region.y = size - region.y - region.height;
                    cv::Scalar mean, deviation;
                    cv::meanStdDev(layout(region), mean, deviation);
                    return GrayRegion{mean[0], deviation[0] * deviation[0]};
                };

                const auto elbow = sample({3, 3, 3, 3});
                const auto inner = sample({14, 14, 11, 11});
                long_corner[i] = brighter_than(elbow, inner) &&
                                 brighter_than(sample({14, 3, 11, 3}), inner) &&
                                 brighter_than(sample({3, 14, 3, 11}), inner);

                const auto notch = sample({11, 11, 3, 3});
                const auto horizontal = sample({16, 3, 5, 3});
                const auto vertical = sample({3, 16, 3, 5});
                const double half_difference = (horizontal.mean_ - vertical.mean_) / 2;
                // 两处暗间隙等大，合并时还需计入两处均值之差的方差。
                const GrayRegion gap{(horizontal.mean_ + vertical.mean_) / 2,
                                     (horizontal.variance_ + vertical.variance_) / 2 + half_difference * half_difference};
                short_corner[i] = brighter_than(elbow, notch) && brighter_than(elbow, gap);
            }

            // 枚举短 M 的位置，其余三个位置都必须符合长 L。
            for (size_t i = 0; i < 4; ++i)
                if (short_corner[i] && long_corner[(i + 1) % 4] && long_corner[(i + 2) % 4] && long_corner[(i + 3) % 4])
                    return true;
            return false;
        }

        bool adjacent(const cv::Rect &a, const cv::Rect &b)
        {
            // 任一轴间距超界时，欧氏距离也超界。
            const auto span = std::max({a.width, a.height, b.width, b.height});
            const auto dx = std::max({0, a.x - b.br().x, b.x - a.br().x});
            if (dx > span)
                return false;

            const auto dy = std::max({0, a.y - b.br().y, b.y - a.br().y});
            return dy <= span && std::hypot(static_cast<double>(dx), static_cast<double>(dy)) <= span;
        }
    }

    std::vector<MatchQuad> match_quads(const PreparedFrame &frame,
                                       const std::vector<WhiteComponent> &components,
                                       const GeometryConfig &config, cv::Mat &layout)
    {
        // 未访问组件按原下标串成链，末槽是哨兵，存放链头。
        const auto end = components.size();
        std::vector<size_t> next(end + 1);
        std::iota(next.begin(), next.end(), size_t{1});
        next[end] = 0;

        std::vector<MatchQuad> result;
        std::vector<size_t> members;
        std::vector<cv::Point> pixels, hull, quad;
        while (next[end] != end)
        {
            const auto seed = next[end];
            next[end] = next[seed];
            members.assign(1, seed);
            auto bounds = components[seed].bounding_box_;

            for (size_t k = 0; k < members.size() && next[end] != end; ++k)
            {
                auto previous = end;
                for (auto j = next[end]; j != end; j = next[j])
                {
                    if (adjacent(components[members[k]].bounding_box_, components[j].bounding_box_))
                    {
                        next[previous] = next[j];
                        members.push_back(j);
                        bounds |= components[j].bounding_box_;
                    }
                    else
                        previous = j;
                }
            }

            if (members.size() < 4)
                continue;

            pixels.clear();
            for (auto i : members)
            {
                const auto &box = components[i].bounding_box_;
                // 只让至少达到最小白块投影尺寸一半的轮廓参与凸包，8 / 80 / 2 = 1 / 20。
                if (!components[i].touches_border_ && box.width * 20 >= bounds.width && box.height * 20 >= bounds.height)
                    pixels.insert(pixels.end(), components[i].contour_.begin(), components[i].contour_.end());
            }
            if (pixels.size() < 4)
                continue;

            cv::convexHull(pixels, hull);

            for (double fraction : approximation_scales)
            {
                cv::approxPolyDP(hull, quad, config.approximation_epsilon_ * fraction, true);
                if (quad.size() == 4)
                    break;
            }

            if (quad.size() != 4 || !verify_layout(frame.image_, {quad[0], quad[1], quad[2], quad[3]}, layout))
                continue;

            MatchQuad match;
            for (int i = 0; i < 4; ++i)
                // 将工作图粗角换算到原图像素中心。
                match[i] = frame.work_to_original(quad[i]);
            result.push_back(match);
        }
        return result;
    }
}
