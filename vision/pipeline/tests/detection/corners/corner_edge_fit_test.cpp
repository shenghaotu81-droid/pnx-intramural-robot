#include "block3_fixture.hpp"
#include "corners/corner_edge_fit.hpp"
#include "assertions.hpp"
#include <iostream>
#include <fstream>
int main()
{
    try{
        using test_support::check;
        const auto config = fixture::corner_config();
        const auto epsilon = mark::detector::GeometryConfig{}.approximation_epsilon_;
        cv::Mat roi_buffer;
        for (double angle:{-8., 0., 8.})
        {
            auto s = fixture::scene(960, 720, angle);
            const mark::detector::OriginalContourIndex index(s.frame, s.quad, config.roi_margin_px_, roi_buffer);
            auto result = mark::detector::resolve_observed_corners(
                s.quad, index, {epsilon / s.frame.scale_x_, epsilon / s.frame.scale_y_});
            check(bool(result.corners_), "single L2 failed");
            for (size_t i = 0; i < 4; ++i)
                check(cv::norm((*result.corners_)[i] - s.quad[i]) < 2., "truth corner precision dropped");
        }
        const auto scene = fixture::scene();
        // 下方 S 与短 M 共右边，只有上边能区分两者。
        auto displaced = scene.quad;
        displaced[1].y += 44;
        const auto corrected = mark::detector::decode_stage(scene.frame, {displaced}, config, roi_buffer, epsilon);
        check(corrected.detections_.size() == 1 &&
              cv::norm(cv::Point2d(corrected.detections_[0].corners_[1]) - scene.quad[1]) < 2.,
              "one conflicting edge did not reselect the short corner");

        // 零外扩使角片碰到 ROI 边缘，当前候选应直接丢弃。
        auto tight = config;
        tight.roi_margin_px_ = 0;
        const auto cropped = mark::detector::decode_stage(scene.frame, {scene.quad}, tight, roi_buffer, epsilon);
        check(cropped.detections_.empty() &&
              cropped.diagnostics_ == std::vector<std::string>{"TRUNCATED_ORIGINAL_SUPPORT"},
              "truncated ROI was recovered using full-image support");

        // 固定实拍轮廓验证圆角、断续支持下的单次 L2 拟合。
        std::ifstream input(std::filesystem::path(VISION_SOURCE_ROOT) / "tests/fixtures/frame784_corner.txt");
        size_t frame, match, physical, n;
        input >> frame >> match >> physical >> n;
        check(bool(input) && n > 0, "frozen fixture missing");
        cv::Point2d edges[4];
        for (auto &p:edges)
            input >> p.x >> p.y;
        std::vector<cv::Point> contour_(n);
        for (auto &p:contour_)
            input >> p.x >> p.y;
        std::string why;
        auto recovered = mark::detector::fit_observed_corner(contour_, edges[1], {edges[0], edges[3]}, why);
        check(recovered && cv::norm(recovered->point_ - cv::Point2d(352.31130088909686, 322)) < .5, "old periodic real-world counterexample not recovered by single L2");

        check(!mark::detector::fit_observed_corner({}, {0, 0}, {{{1, 0}, {0, 1}}}, why), "empty support accepted");
        std::vector<cv::Point> line;
        for (int i = 0; i < 20; ++i)
            line.emplace_back(i, 0);
        check(!mark::detector::fit_observed_corner(line, {0, 0}, {{{1, 0}, {0, 1}}}, why), "one line invented corner");
        check(!mark::detector::fit_observed_corner(line, {0, 0}, {{{0, 0}, {0, 1}}}, why), "zero guidance accepted");
        return 0;
    }
    catch (const std::exception &e){
        std::cerr << e.what() << '\n';
        return 1;
    }
}
