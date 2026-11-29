// 加载 serial.yaml 的声明
#pragma once

#include "serial/config.hpp"
#include <filesystem>

namespace serial
{
    SerialConfig load_serial_config(const std::filesystem::path &path);
}