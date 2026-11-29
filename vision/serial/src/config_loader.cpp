// 配置加载器实现：读 serial.yaml，缺字段留默认值，缺文件抛错
#include "serial/config_loader.hpp"

#include <opencv2/core.hpp>
#include <stdexcept>

namespace serial
{
    SerialConfig load_serial_config(const std::filesystem::path &path)
    {
        cv::FileStorage fs(path.string(), cv::FileStorage::READ);
        if (!fs.isOpened())
            throw std::runtime_error("SERIAL_CONFIG_OPEN_FAILED:" + path.string());

        SerialConfig config;
        if (!fs["device"].empty())  // 缺字段就留结构体默认值
            fs["device"] >> config.device;
        if (!fs["baudrate"].empty())
            fs["baudrate"] >> config.baudrate;
        if (!fs["ack_timeout_ms"].empty())
            fs["ack_timeout_ms"] >> config.ack_timeout_ms;
        if (!fs["max_retries"].empty())
            fs["max_retries"] >> config.max_retries;
        return config;
    }
}
