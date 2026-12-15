cmake_minimum_required(VERSION 3.16)
project(localization LANGUAGES CXX)

# 定位状态库：相对参照的朝向角与垂直距离，量测纠正 + 速度积分。
add_library(localization src/localizer.cpp)
target_include_directories(localization PUBLIC include)
target_compile_features(localization PUBLIC cxx_std_17)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    include(CTest)

    if(BUILD_TESTING)
        add_subdirectory(tests)
    endif()
endif()
