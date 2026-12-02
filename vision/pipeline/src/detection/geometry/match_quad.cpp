// 在相邻白片中匹配三 L 一短 M，并返回原图粗四角。
#include "geometry/match_quad.hpp"
#include "geometry/contour_topology.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace mark::detector
{
    namespace
    {
        // 用同一组尺度简化白片轮廓和组轮廓。
        constexpr std::array<double, 6> approximation_scales{1.0, 0.5, 0.75, 1.25, 1.5, 2.0};

        // 判断角片是否为六边一凹，且最近外角满足 outer == (notch + 3) % 6。
        bool corner_topology(const WhiteComponent &component, const GeometryConfig &config,
                             const cv::Point *corner = nullptr)
        {
            // 多边形简化只会删点，少于六点的轮廓无法通过角片拓扑检查。
            if (component.contour_.size() < 6)
                return false;

            for (double fraction : approximation_scales)
            {
                const double epsilon = config.approximation_epsilon_ * fraction;
                std::vector<cv::Point> simple;
                cv::approxPolyDP(component.contour_, simple, epsilon, true);

                // 简化顶点来自原轮廓，因此回查时一定能找到。
                for (const auto &p : corner_topology_polygons(component.contour_, simple, epsilon))
                {
                    std::array<double, 6> turns;
                    int concave = 0;
                    bool flat = false;
                    for (size_t i = 0; i < 6; ++i)
                    {
                        // 叉积与有向面积同号对应凸点，异号对应凹点，不依赖图像 y 轴朝向。
                        const double turn = turns[i] = normalized_turn(p, i);
                        concave += (turn < 0);
                        flat |= (turn == 0);
                    }

                    if (concave != 1 || flat)
                        continue;

                    if (!corner)
                        return true;
                    size_t outer = 0, notch = 0;
                    for (size_t i = 0; i < 6; ++i)
                    {
                        if (turns[i] < 0)
                            notch = i;

                        if (cv::norm(p[i] - cv::Point2d(*corner)) <
                            cv::norm(p[outer] - cv::Point2d(*corner)))
                            outer = i;
                    }

                    if (outer == (notch + 3) % 6)
                        return true;
                }
            }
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
                                       const GeometryConfig &config)
    {
        // 未访问组件按原下标串成链，末槽是哨兵，存放链头。
        const auto end = components.size();
        std::vector<size_t> next(end + 1);
        std::iota(next.begin(), next.end(), size_t{1});
        next[end] = 0;

        std::vector<MatchQuad> result;
        while (next[end] != end)
        {
            const auto seed = next[end];
            next[end] = next[seed];
            std::vector<size_t> members{seed};

            for (size_t k = 0; k < members.size() && next[end] != end; ++k)
            {
                auto previous = end;
                for (auto j = next[end]; j != end; j = next[j])
                {
                    if (adjacent(components[members[k]].bounding_box_, components[j].bounding_box_))
                    {
                        next[previous] = next[j];
                        members.push_back(j);
                    }
                    else
                        previous = j;
                }
            }

            std::vector<cv::Point> pixels, hull, q;

            for (auto i : members)
                if (!components[i].touches_border_ && corner_topology(components[i], config))
                    pixels.insert(pixels.end(), components[i].contour_.begin(), components[i].contour_.end());
            if (pixels.size() < 4)
                continue;

            cv::convexHull(pixels, hull);

            for (double fraction : approximation_scales)
            {
                cv::approxPolyDP(hull, q, config.approximation_epsilon_ * fraction, true);
                if (q.size() == 4)
                    break;
            }

            if (q.size() != 4)
                continue;

            int short_count = 0;
            bool valid = true;

            for (size_t i = 0; i < q.size(); ++i)
            {
                const auto owner = std::find_if(members.begin(), members.end(), [&](size_t member)
                {
                    const auto &contour = components[member].contour_;
                    return std::find(contour.begin(), contour.end(), q[i]) != contour.end();
                });
                if (owner == members.end() || !corner_topology(components[*owner], config, &q[i]))
                {
                    valid = false;
                    break;
                }
                const auto &component = components[*owner];

                double span = 0;
                for (size_t j : {(i + 3) % 4, (i + 1) % 4})
                {
                    const cv::Point2d d = cv::Point2d(q[j]) - cv::Point2d(q[i]);
                    double lo = INFINITY, hi = -INFINITY;
                    for (auto p : component.contour_)
                    {
                        const double t = (cv::Point2d(p) - cv::Point2d(q[i])).dot(d) / d.dot(d);

                        lo = std::min(lo, t);
                        hi = std::max(hi, t);
                    }

                    span = std::max(span, hi - lo);
                }

                // 按角片跨度区分唯一的短 M。
                if (span < 22.0 / 80)
                {
                    ++short_count;
                }
            }

            if (!valid || short_count != 1)
                continue;

            MatchQuad match;
            for (int i = 0; i < 4; ++i)
                // 将工作图粗角换算到原图像素中心。
                match[i] = frame.work_to_original(q[i]);
            result.push_back(match);
        }
        return result;
    }
}
