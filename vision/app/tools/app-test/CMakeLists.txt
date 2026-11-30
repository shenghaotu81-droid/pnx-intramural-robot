# 跟 MARK 测试 部署app ：相机 → 管线 → 适配 → 控制 → 串口，全链路验证(含显示)。
add_executable(app_test main.cpp)
target_compile_features(app_test PRIVATE cxx_std_17)
target_link_libraries(app_test PRIVATE
    camera
    vision_pipeline
    adapter
    controller
    serial
    display
)
