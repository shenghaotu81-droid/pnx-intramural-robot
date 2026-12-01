#pragma once
#include <string>
#include <filesystem>
#include <opencv2/core/types.hpp>

namespace mark
{
    // 离线工作图尺寸和输出选项；关闭叠加后仍写位姿、轨迹和汇总。
    struct OfflineRunConfig
    {
        std::string run_directory_{"outputs/marker"};
        std::string video_filename_{"overlay.avi"};
        bool overlay_{true};    // 开关包在 offline_runner 的导出调用外面
        cv::Size work_size_{832, 624};
    };

    struct AppConfig
    {
        OfflineRunConfig offline_;
    };

    OfflineRunConfig load_offline_config(const std::filesystem::path &);
}
