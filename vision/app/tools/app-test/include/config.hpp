// app-test 临时配置，便于修改检测对象
#pragma once

namespace app_test
{
    struct App_testConfig
    {
        bool mark_enabled_ = true; // 是否启用 MARK 检测
        bool tag_enabled_ = true;  // 是否启用 TAG 检测
    };

} // namespace app_test