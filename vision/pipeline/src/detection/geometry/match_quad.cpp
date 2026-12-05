// 从白片邻接组筛选四片组合，用归一布局验真并选择粗框。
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
        // 按原探针顺序取候选凸包的第一个四边形。
        constexpr std::array<double, 6> approximation_scales{1.0, 0.5, 0.75, 1.25, 1.5, 2.0};
        constexpr int mark_span = 80;
        constexpr int layout_size = mark_span + 1;
        // 最小白块投影边长的一半为 8 / 80 / 2。
        constexpr int component_ratio = 20;

        struct GrayRegion
        {
            double mean_, variance_;
        };

        // 所有亮暗区域对共用同一条判据，尺度由这对区域的灰度起伏给出。
        bool brighter_than(const GrayRegion &light, const GrayRegion &dark)
        {
            return light.mean_ - dark.mean_ > std::sqrt(light.variance_ + dark.variance_);
        }

        // 稀疏取样沿用 OpenCV 线性插值的分数步长和零填充。
        int sample_gray(const cv::Mat &gray, const cv::Matx33d &projection, int x, int y)
        {
            constexpr int steps = cv::INTER_TAB_SIZE;
            const auto p = projection * cv::Vec3d(x, y, 1);
            const double dx = p[0] * steps / p[2], dy = p[1] * steps / p[2];
            if (!(dx > -steps && dx < gray.cols * steps && dy > -steps && dy < gray.rows * steps))
                return 0;

            const int ix = cvRound(dx), iy = cvRound(dy);
            const int left = ix >> cv::INTER_BITS, top = iy >> cv::INTER_BITS;
            const int wx = ix & (steps - 1), wy = iy & (steps - 1);
            const auto pixel = [&](int col, int row)
            {
                return (unsigned(col) < unsigned(gray.cols) && unsigned(row) < unsigned(gray.rows))
                           ? gray.ptr<uint8_t>(row)[col] : 0;
            };
            const int upper = (steps - wx) * pixel(left, top) + wx * pixel(left + 1, top);
            const int lower = (steps - wx) * pixel(left, top + 1) + wx * pixel(left + 1, top + 1);
            return ((steps - wy) * upper + wy * lower + steps * steps / 2) / (steps * steps);
        }

        std::optional<cv::Matx33d> verify_layout(const cv::Mat &work_gray, const CornerPoints &quad)
        {
            std::string reason;
            const auto ordered = order_screen_corners(quad, reason);
            if (!ordered)
                return {};

            // 80 mm 的结构边长映射为 0–80 的坐标，保留两端像素。
            const auto &p = *ordered;
            const auto a = p[1] - p[2], b = p[3] - p[2], c = p[0] - p[1] + p[2] - p[3];
            const auto det = a.cross(b);
            const auto u = c.cross(b) / det, v = a.cross(c) / det;
            const auto x = (p[1] * (1 + u) - p[0]) / mark_span;
            const auto y = (p[3] * (1 + v) - p[0]) / mark_span;
            const cv::Matx33d projection(x.x, y.x, p[0].x, x.y, y.y, p[0].y, u / mark_span, v / mark_span, 1);

            // 同一组区域沿各角的两条内向边取样。
            const auto sample = [&](size_t corner, cv::Rect region)
            {
                if (corner == 1 || corner == 2)
                    region.x = layout_size - region.x - region.width;
                if (corner == 2 || corner == 3)
                    region.y = layout_size - region.y - region.height;

                int sum = 0, squares = 0;
                for (int row = region.y; row < region.br().y; ++row)
                    for (int col = region.x; col < region.br().x; ++col)
                    {
                        const int gray = sample_gray(work_gray, projection, col, row);
                        sum += gray;
                        squares += gray * gray;
                    }
                const double mean = double(sum) / region.area();
                return GrayRegion{mean, double(squares) / region.area() - mean * mean};
            };

            const auto short_corner = [&](size_t i, const GrayRegion &elbow)
            {
                if (!brighter_than(elbow, sample(i, {11, 11, 3, 3})))
                    return false;
                const auto horizontal = sample(i, {16, 3, 5, 3});
                const auto vertical = sample(i, {3, 16, 3, 5});
                const double half_difference = (horizontal.mean_ - vertical.mean_) / 2;
                // 两处暗间隙等大，合并时还需计入两处均值之差的方差。
                const GrayRegion gap{(horizontal.mean_ + vertical.mean_) / 2,
                                     (horizontal.variance_ + vertical.variance_) / 2 + half_difference * half_difference};
                return brighter_than(elbow, gap);
            };

            // 只允许一角缺少长 L 支持，该角必须符合短 M。
            std::array<GrayRegion, 4> elbows;
            bool found_short = false;
            for (size_t i = 0; i < elbows.size(); ++i)
            {
                const auto elbow = sample(i, {3, 3, 3, 3}), inner = sample(i, {14, 14, 11, 11});
                elbows[i] = elbow;
                if (brighter_than(elbow, inner) && brighter_than(sample(i, {14, 3, 11, 3}), inner) &&
                    brighter_than(sample(i, {3, 14, 3, 11}), inner))
                    continue;
                if (found_short || !short_corner(i, elbow))
                    return {};
                found_short = true;
            }
            for (size_t i = 0; i < elbows.size() && !found_short; ++i)
                found_short = short_corner(i, elbows[i]);
            if (!found_short)
                return {};
            return projection;
        }

        double layout_contrast(const cv::Mat &work_gray, const cv::Matx33d &projection,
                               cv::Mat &layout, cv::Mat &integral)
        {
            // MARK 规则图的亮区包含三长 L、短 M 和两块 S，按互不重叠的矩形保存。
            static const auto bright_regions = []
            {
                std::array<std::array<cv::Rect, 10>, 4> result;
                result[0] = {{{0, 0, 31, 9}, {0, 9, 9, 22},
                              {0, 72, 31, 9}, {0, 50, 9, 22},
                              {50, 72, 31, 9}, {72, 50, 9, 22},
                              {66, 0, 15, 9}, {72, 9, 9, 6}, {50, 0, 9, 9}, {72, 22, 9, 9}}};
                for (size_t rotation = 1; rotation < result.size(); ++rotation)
                    for (size_t i = 0; i < result[rotation].size(); ++i)
                    {
                        const auto &region = result[rotation - 1][i];
                        result[rotation][i] = {layout_size - region.br().y, region.x, region.height, region.width};
                    }
                return result;
            }();
            static const int light_area = std::accumulate(bright_regions[0].begin(), bright_regions[0].end(), 0,
                [](int area, const cv::Rect &region) { return area + region.area(); });
            constexpr int area = layout_size * layout_size;
            cv::warpPerspective(work_gray, layout, projection, {layout_size, layout_size},
                                cv::INTER_LINEAR | cv::WARP_INVERSE_MAP);
            cv::integral(layout, integral, CV_32S);
            const double sum = integral.at<int>(layout_size, layout_size);

            // 积分图的零边界使矩形右下开边界可直接用于求和。
            double best_light = 0;
            for (const auto &regions : bright_regions)
            {
                int light_sum = 0;
                for (const auto &region : regions)
                {
                    const auto end = region.br();
                    const auto *top = integral.ptr<int>(region.y), *bottom = integral.ptr<int>(end.y);
                    light_sum += bottom[end.x] - bottom[region.x] - top[end.x] + top[region.x];
                }
                best_light = std::max(best_light, light_sum * (1.0 / light_area));
            }
            return best_light - (sum - best_light * light_area) / (area - light_area);
        }

        struct Notch
        {
            cv::Point2d inward_;
            double bound_;

            bool beyond(const cv::Rect &box) const
            {
                const cv::Point2d inside(inward_.x > 0 ? box.br().x : box.x, inward_.y > 0 ? box.br().y : box.y);
                return inward_.dot(inside) >= bound_;
            }
        };

        struct Piece
        {
            std::vector<cv::Point> hull_;
            std::optional<Notch> notch_;
        };

        std::optional<Notch> deepest_notch(const std::vector<cv::Point> &contour, const std::vector<int> &hull)
        {
            if (contour.size() < 6 || hull.size() < 4)
                return {};

            // 二维像素取整可让两点的相对位置变化至多 √2 px。
            const double pixel_error = std::sqrt(2.0);
            double depth = pixel_error;
            std::optional<Notch> notch;
            for (size_t i = 0; i < hull.size(); ++i)
            {
                const auto first = hull[i], last = hull[(i + 1) % hull.size()];
                const cv::Point2d bridge = contour[last] - contour[first];
                const double span = cv::norm(bridge);
                for (auto j = (first + 1) % contour.size(); j != size_t(last); j = (j + 1) % contour.size())
                {
                    const double delta = bridge.cross(contour[j] - contour[first]) / span;
                    if (std::abs(delta) > depth)
                    {
                        depth = std::abs(delta);
                        const double sign = delta > 0 ? 1.0 : -1.0;
                        const cv::Point2d inward(sign * bridge.y / span, -sign * bridge.x / span);
                        notch = Notch{inward, inward.dot(contour[first]) - pixel_error};
                    }
                }
            }
            return notch;
        }

        int axis_gap(int a, int a_end, int b, int b_end)
        {
            return std::max({0, a - b_end, b - a_end});
        }

        bool adjacent(const cv::Rect &a, const cv::Rect &b)
        {
            // 任一轴间距超界时，欧氏距离也超界。
            const auto span = std::max({a.width, a.height, b.width, b.height});
            const auto dx = axis_gap(a.x, a.br().x, b.x, b.br().x);
            if (dx > span)
                return false;

            const auto dy = axis_gap(a.y, a.br().y, b.y, b.br().y);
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
        std::vector<size_t> members, anchors, other, fourth_candidates;
        std::vector<Piece> pieces(end);
        std::vector<int> hull_indices;
        std::vector<cv::Point> pixels, hull, quad;
        std::vector<std::array<size_t, 3>> triples;
        cv::Mat integral;
        const auto &epsilon = config.approximation_epsilon_;
        const auto box = [&](size_t id) -> const cv::Rect & { return components[id].bounding_box_; };
        const auto nearby = [&](size_t i, size_t j)
        {
            // 共边白臂的投影占边过半，轴向允许沿用简化容差。
            const auto &a = box(i), &b = box(j);
            return axis_gap(a.x, a.br().x, b.x, b.br().x) <= a.width + b.width + epsilon &&
                   axis_gap(a.y, a.br().y, b.y, b.br().y) <= a.height + b.height + epsilon;
        };
        const auto faces = [&](size_t anchor, size_t id) { return pieces[anchor].notch_->beyond(box(id)); };

        while (next[end] != end)
        {
            const auto seed = next[end];
            next[end] = next[seed];
            members.assign(1, seed);

            for (size_t k = 0; k < members.size() && next[end] != end; ++k)
            {
                auto previous = end;
                for (auto j = next[end]; j != end; j = next[j])
                {
                    if (adjacent(box(members[k]), box(j)))
                    {
                        next[previous] = next[j];
                        members.push_back(j);
                    }
                    else
                        previous = j;
                }
            }

            if (members.size() < 4)
                continue;

            anchors.clear();
            other.clear();
            for (const auto id : members)
            {
                const auto &component = components[id];
                if (component.touches_border_ || component.contour_.size() < 3)
                    continue;

                // 单片凸顶点按轮廓顺序排列，同一邻接组内各候选复用。
                cv::convexHull(component.contour_, hull_indices);
                std::sort(hull_indices.begin(), hull_indices.end());
                auto &piece = pieces[id];
                piece.hull_.reserve(hull_indices.size());
                for (auto index : hull_indices)
                    piece.hull_.push_back(component.contour_[index]);
                piece.notch_ = deepest_notch(component.contour_, hull_indices);
                (piece.notch_ ? anchors : other).push_back(id);
            }

            // 从朝向相容的局部邻接边生成长角三元组。
            std::vector<std::vector<size_t>> links(anchors.size()), fourth(anchors.size());
            for (size_t i = 0; i < anchors.size(); ++i)
            {
                const auto id = anchors[i];
                for (size_t j = i + 1; j < anchors.size(); ++j)
                {
                    const auto neighbor = anchors[j];
                    if (nearby(id, neighbor) && faces(id, neighbor) && faces(neighbor, id))
                    {
                        links[i].push_back(j);
                        links[j].push_back(i);
                    }
                }
                for (auto id_other : other)
                    if (nearby(id, id_other))
                        fourth[i].push_back(id_other);
            }

            triples.clear();
            for (size_t i = 0; i < links.size(); ++i)
                for (size_t j = 0; j < links[i].size(); ++j)
                    for (size_t k = j + 1; k < links[i].size(); ++k)
                    {
                        const auto left = links[i][j], right = links[i][k];
                        if (!faces(anchors[left], anchors[right]) || !faces(anchors[right], anchors[left]))
                            continue;
                        std::array<size_t, 3> triple{i, left, right};
                        std::sort(triple.begin(), triple.end());
                        triples.push_back(triple);
                    }
            std::sort(triples.begin(), triples.end());
            triples.erase(std::unique(triples.begin(), triples.end()), triples.end());

            std::optional<CornerPoints> best_quad;
            cv::Matx33d first_projection;
            std::optional<double> best_score;
            const auto fit = [&](const std::array<size_t, 4> &selected)
            {
                pixels.clear();
                for (auto id : selected)
                {
                    const auto &vertices = pieces[id].hull_;
                    pixels.insert(pixels.end(), vertices.begin(), vertices.end());
                }
                cv::convexHull(pixels, hull);
                for (double scale : approximation_scales)
                {
                    cv::approxPolyDP(hull, quad, epsilon * scale, true);
                    if (quad.size() == 4)
                        break;
                }

                if (quad.size() != 4)
                    return;
                // 每块白片各提供一个凸包顶点。
                for (auto id : selected)
                {
                    const auto &vertices = pieces[id].hull_;
                    if (std::none_of(quad.begin(), quad.end(),
                                     [&](auto point) { return std::find(vertices.begin(), vertices.end(), point) != vertices.end(); }))
                        return;
                }

                const CornerPoints candidate{quad[0], quad[1], quad[2], quad[3]};
                const auto projection = verify_layout(frame.image_, candidate);
                if (!projection)
                    return;

                // 只有第二套候选通过后才归一完整方片比较灰度差。
                if (best_quad)
                {
                    if (!best_score)
                        best_score = layout_contrast(frame.image_, first_projection, layout, integral);
                    const auto score = layout_contrast(frame.image_, *projection, layout, integral);
                    if (score <= *best_score)
                        return;
                    best_score = score;
                }
                else
                    first_projection = *projection;
                best_quad = candidate;
            };

            for (const auto &[i, j, k] : triples)
            {
                const auto a = anchors[i], b = anchors[j], c = anchors[k];
                const auto bounds = box(a) | box(b) | box(c);
                const int width = component_ratio * std::min({box(a).width, box(b).width, box(c).width});
                const int height = component_ratio * std::min({box(a).height, box(b).height, box(c).height});
                if (bounds.width > width || bounds.height > height)
                    continue;

                // 仅在三块长角的局部邻域寻找第四块。
                const auto add = [&](size_t id)
                {
                    const auto candidate_bounds = bounds | box(id);
                    if (candidate_bounds.width <= std::min(width, component_ratio * box(id).width) &&
                        candidate_bounds.height <= std::min(height, component_ratio * box(id).height) &&
                        faces(a, id) && faces(b, id) && faces(c, id))
                        fit({a, b, c, id});
                };
                for (size_t l = k + 1; l < anchors.size(); ++l)
                {
                    const auto id = anchors[l];
                    if (nearby(id, a) || nearby(id, b) || nearby(id, c))
                        add(id);
                }
                fourth_candidates = fourth[i];
                fourth_candidates.insert(fourth_candidates.end(), fourth[j].begin(), fourth[j].end());
                fourth_candidates.insert(fourth_candidates.end(), fourth[k].begin(), fourth[k].end());
                std::sort(fourth_candidates.begin(), fourth_candidates.end());
                fourth_candidates.erase(std::unique(fourth_candidates.begin(), fourth_candidates.end()), fourth_candidates.end());
                for (auto id : fourth_candidates)
                    add(id);
            }

            if (best_quad)
            {
                // 将工作图粗角换算到原图像素中心。
                MatchQuad match;
                for (size_t i = 0; i < match.size(); ++i)
                    match[i] = frame.work_to_original((*best_quad)[i]);
                result.push_back(match);
            }
        }
        return result;
    }
}
