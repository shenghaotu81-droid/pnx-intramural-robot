cmake_minimum_required(VERSION 3.16)
project(gyro LANGUAGES CXX)

find_package(OpenCV REQUIRED COMPONENTS core)

# MaixCAM 板端库。正式部署工程从本目录收集源文件并提供 MaixCDK peripheral。
add_library(gyro src/config_loader.cpp src/gyro.cpp)
target_include_directories(gyro PUBLIC include)
target_compile_features(gyro PUBLIC cxx_std_17)
target_link_libraries(gyro PRIVATE opencv_core peripheral)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    include(CTest)
    if(BUILD_TESTING)
        add_subdirectory(tests)
    endif()
endif()
