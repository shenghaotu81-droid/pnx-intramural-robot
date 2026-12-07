#include "config_loader.hpp"

#include<opencv2/core.hpp>

#include <stdexcept>

namespace app_test
{
    App_testConfig load_app_test_config(const std::filesystem::path &path)
    {
        cv::FileStorage fs(path.string(), cv::FileStorage::READ);
        if (!fs.isOpened())
            throw std::runtime_error("APP_TEST_CONFIG_OPEN_FAILED:" + path.string());

        App_testConfig config;
        if (!fs["mark_enabled"].empty())
            fs["mark_enabled"] >> config.mark_enabled_;
        if (!fs["tag_enabled"].empty())
            fs["tag_enabled"] >> config.tag_enabled_;
        return config;
    }
} // namespace app_test
