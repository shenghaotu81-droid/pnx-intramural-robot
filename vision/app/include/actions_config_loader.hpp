// 从 YAML 加载动作参数。
#pragma once

#include "actions_config.hpp"

#include <filesystem>

namespace app
{
    // 省略的字段保留 ActionsConfig 默认值。文件打不开时抛 std::runtime_error。
    ActionsConfig load_actions_config(const std::filesystem::path &path);
} // namespace app
