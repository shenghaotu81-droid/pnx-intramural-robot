#include "actions_config_loader.hpp"

#include <opencv2/core.hpp>
#include <stdexcept>

namespace app
{
    ActionsConfig load_actions_config(const std::filesystem::path &path)
    {
        cv::FileStorage fs(path.string(), cv::FileStorage::READ);
        if (!fs.isOpened())
            throw std::runtime_error("ACTIONS_CONFIG_OPEN_FAILED:" + path.string());

        // 只覆盖 YAML 中给出的字段，其余沿用 ActionsConfig 的默认值。
        ActionsConfig config;
        if (!fs["search_rotate_min_heading"].empty())
            fs["search_rotate_min_heading"] >> config.search_rotate_min_heading;
        if (!fs["search_rotate_max_heading"].empty())
            fs["search_rotate_max_heading"] >> config.search_rotate_max_heading;
        if (!fs["search_lateral_velocity"].empty())
            fs["search_lateral_velocity"] >> config.search_lateral_velocity;
        if (!fs["heading_deadband"].empty())
            fs["heading_deadband"] >> config.heading_deadband;
        return config;
    }
} // namespace app
