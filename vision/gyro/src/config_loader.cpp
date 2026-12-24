// gyro.yaml 加载，沿用 OpenCV FileStorage。
#include "gyro/config_loader.hpp"

#include <opencv2/core.hpp>
#include <cmath>
#include <stdexcept>
#include <string>

namespace gyro
{
    GyroConfig load_gyro_config(const std::filesystem::path &path)
    {
        cv::FileStorage fs(path.string(), cv::FileStorage::READ);
        if (!fs.isOpened())
            throw std::runtime_error("GYRO_CONFIG_OPEN_FAILED:" + path.string());

        GyroConfig config;
        if (const auto node = fs["axis"]; !node.empty())
        {
            std::string axis;
            node >> axis;
            if (axis == "x")
                config.axis = Axis::X;
            else if (axis == "y")
                config.axis = Axis::Y;
            else if (axis == "z")
                config.axis = Axis::Z;
            else
                throw std::runtime_error("GYRO_CONFIG_INVALID_AXIS:" + path.string());
        }
        if (!fs["sign"].empty())
            fs["sign"] >> config.sign;
        if (!fs["calibration_samples"].empty())
            fs["calibration_samples"] >> config.calibration_samples;
        if (!fs["scale"].empty())
            fs["scale"] >> config.scale;
        if (config.sign != 1 && config.sign != -1)
            throw std::runtime_error("GYRO_CONFIG_INVALID_SIGN:" + path.string());
        if (config.calibration_samples <= 0)
            throw std::runtime_error("GYRO_CONFIG_INVALID_SAMPLE_COUNT:" + path.string());
        if (!std::isfinite(config.scale) || config.scale <= 0.0)
            throw std::runtime_error("GYRO_CONFIG_INVALID_SCALE:" + path.string());
        return config;
    }
} // namespace gyro
