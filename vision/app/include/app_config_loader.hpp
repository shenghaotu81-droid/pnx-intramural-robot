// 从 YAML 加载正式主程序参数。
#pragma once

#include "app_config.hpp"

#include <filesystem>

namespace app
{
    // 省略的字段保留 AppConfig 默认值。文件打不开时抛 std::runtime_error。
    AppConfig load_app_config(const std::filesystem::path &path);
} // namespace app
