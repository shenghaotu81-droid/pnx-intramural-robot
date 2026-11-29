cmake_minimum_required(VERSION 3.16)
project(serial LANGUAGES CXX)

find_package(OpenCV REQUIRED COMPONENTS core)

# 串口库：MaixCam 与控制板之间的串口通信（协议 v0.4）
add_library(serial src/serial.cpp src/codec.cpp src/config_loader.cpp src/crc.cpp)
target_include_directories(serial PUBLIC include)
target_compile_features(serial PUBLIC cxx_std_17)
target_link_libraries(serial PRIVATE opencv_core)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    include(CTest)

    if(BUILD_TESTING)
        add_subdirectory(tests)
    endif()
endif()