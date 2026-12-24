cmake_minimum_required(VERSION 3.16)
project(app LANGUAGES CXX)

find_package(Threads REQUIRED)
find_package(OpenCV REQUIRED COMPONENTS core)

# 独立构建时补齐动作库依赖，adapter 会一并引入 controller。
if(NOT TARGET adapter)
    add_subdirectory(../adapter adapter)
endif()
if(NOT TARGET localization)
    add_subdirectory(../localization localization)
endif()

# 正式 app 组件库：速度发送线程、动作库和主程序的配置、投放窗口与限幅。
add_library(app
    src/speed_sender.cpp
    src/state_machine.cpp
    src/actions.cpp
    src/actions_config_loader.cpp
    src/app_config_loader.cpp
    src/deliver_window.cpp
    src/limits.cpp
    src/round.cpp
)
target_include_directories(app PUBLIC include ../serial/include)
target_compile_features(app PUBLIC cxx_std_17)
target_link_libraries(app PUBLIC Threads::Threads adapter controller localization opencv_core)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    include(CTest)

    if(BUILD_TESTING)
        add_subdirectory(tests)
    endif()
else()
    # 两个板端入口只在视觉顶层构建，独立测试不依赖相机、串口设备和显示。
    add_executable(main main.cpp)
    target_link_libraries(main PRIVATE app camera vision_pipeline serial display gyro)

    add_subdirectory(tools/app-test)
endif()
