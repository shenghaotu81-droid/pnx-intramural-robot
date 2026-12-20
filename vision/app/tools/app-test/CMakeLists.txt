# 板端 MARK / TAG 跟随测试：相机 → 管线 → 适配 → 控制 → 串口 → 显示。

find_package(OpenCV REQUIRED COMPONENTS core)

add_executable(app_test src/main.cpp src/config_loader.cpp)
target_include_directories(app_test PUBLIC include)
target_compile_features(app_test PRIVATE cxx_std_17)
target_link_libraries(app_test PRIVATE
    camera
    vision_pipeline
    adapter
    controller
    serial
    app
    display
    opencv_core
)
