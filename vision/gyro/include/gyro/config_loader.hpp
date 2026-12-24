// 从 gyro.yaml 读取配置，缺项使用 GyroConfig 默认值。
#pragma once

#include "gyro/config.hpp"

#include <filesystem>

namespace gyro
{
    // 文件打不开或参数不合法时抛 std::runtime_error。
    GyroConfig load_gyro_config(const std::filesystem::path &path);
} // namespace gyro
