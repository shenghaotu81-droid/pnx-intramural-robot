#pragma once
#include <array>
#include <filesystem>

namespace mark::detector
{
    struct PreprocessConfig
    {
        int threshold_ = 200; // 原图角片白阈。
    };

    struct GeometryConfig
    {
        int white_threshold_ = 200; // 工作图粗匹配的默认白阈。
        // 候选凸包的简化容差基准，也给共边白臂的间距留余量，单位为工作图像素。
        double approximation_epsilon_ = 2.0;
    };

    struct CornerConfig
    {
        std::array<int, 4> physical_to_screen_{{0, 1, 2, 3}};
        int roi_margin_px_ = 48; // 粗四角外接框在原图像素坐标中的外扩量。
    };

    // 检测参数由分割、几何匹配和角点解码共同使用。
    struct DetectorConfig
    {
        PreprocessConfig preprocess_;
        GeometryConfig geometry_;
        CornerConfig corner_;
    };

    DetectorConfig load_detector_config(const std::filesystem::path &);
}
