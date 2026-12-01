// 仅测试用：固定已核对模型渲染成灰度原图，再生成灰度工作图供真实 preprocess/工作图分割。
// 隔离拟合时用渲染真值四边形；端到端匹配另测，不传模型变换。
#pragma once
#include "preprocess/preprocess.hpp"
#include "vision/types/corner_types.hpp"
#include "pipeline/decode_stage.hpp"
#include "corners/corner_observation.hpp"
#include <opencv2/imgproc.hpp>
#include <filesystem>

namespace fixture
{
    // 使用默认角点配置。
    inline mark::detector::CornerConfig corner_config()
    {
        mark::detector::CornerConfig c;
        return c;
    }

    struct Polygon
    {
        std::vector<cv::Point2f> vertices;
    };
    struct Model
    {
        std::vector<Polygon> polygons;
    };
    inline Model model()
    {
        Model model{{
            {{{0,0}, {30,0}, {30,8}, {8,8}, {8,30}, {0,30}}},
            {{{80,80}, {50,80}, {50,72}, {72,72}, {72,50}, {80,50}}},
            {{{0,80}, {30,80}, {30,72}, {8,72}, {8,50}, {0,50}}},
            {{{66,0}, {80,0}, {80,14}, {72,14}, {72,8}, {66,8}}},
            {{{50,0}, {58,0}, {58,8}, {50,8}}},
            {{{72,22}, {80,22}, {80,30}, {72,30}}}
        }};
        return model;
    }

    struct Scene
    {
        mark::detector::PreparedFrame frame;
        mark::detector::CornerPoints quad;
        Model geometry;
    };

    // 按工作尺寸和旋转角生成合成场景。
    inline Scene scene(int work_width_ = 1440, int work_height_ = 1080, double angle = 0)
    {
        Scene s;
        s.geometry = model();
        mark::detector::FrameInput input{};
        input.frame_id_ = 7;
        input.original_gray_ = cv::Mat::zeros(1080, 1440, CV_8UC1);
        const double rad = angle * CV_PI / 180, cs = std::cos(rad), sn = std::sin(rad);
        auto transform = [&](cv::Point2d p)
                         {
                             p = (p - cv::Point2d(40, 40)) * 2;
                             return cv::Point2d(1000 + cs * p.x - sn * p.y, 750 + sn * p.x + cs * p.y);
                         };
        std::vector<std::vector<cv::Point> > polygons;
        for (const auto &part : s.geometry.polygons)
        {
            std::vector<cv::Point> polygon;
            for (auto p : part.vertices)
                polygon.emplace_back(transform(p));
            polygons.push_back(polygon);
        }
        cv::fillPoly(input.original_gray_, polygons, cv::Scalar(255));
        cv::resize(input.original_gray_, input.work_gray_, {work_width_, work_height_});
        s.frame = mark::detector::preprocess(input, {});
        const std::array<cv::Point2d, 4> model_corners{{{0, 0}, {80, 0}, {80, 80}, {0, 80}}};
        for (size_t i = 0; i < 4; ++i)
            s.quad[i] = transform(model_corners[i]);
        return s;
    }

}
