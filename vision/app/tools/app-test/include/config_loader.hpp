#pragma once

#include "config.hpp"
#include <filesystem>

namespace app_test
{
    App_testConfig load_app_test_config(const std::filesystem::path &path);
} // namespace app_test
