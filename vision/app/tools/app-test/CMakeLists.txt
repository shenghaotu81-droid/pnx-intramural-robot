# 板端 MARK / TAG 跟随测试：相机 → 管线 → 适配 → 控制 → 串口 → 显示。

# 独立打包时复用部署仓的 OpenCV 组件和 SDK 兼容头。
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.18)
    set(CMAKE_BUILD_RPATH_USE_ORIGIN TRUE)
    include(${SDK_PATH}/tools/cmake/compile.cmake)

    set(pnx_opencv_component "$ENV{PNX_DEPLOY_DIR}/cmake/opencv")
    if(NOT EXISTS "${pnx_opencv_component}/CMakeLists.txt")
        message(FATAL_ERROR "Set PNX_DEPLOY_DIR to the deployment repository")
    endif()
    macro(add_subdirectory source)
        if("${source}" STREQUAL "${SDK_PATH}/components/3rd_party/opencv")
            _add_subdirectory("${pnx_opencv_component}" ${ARGN})
        else()
            _add_subdirectory(${ARGV})
        endif()
    endmacro()
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${pnx_opencv_component}/sdk_abi.hpp>")
    project(${PROJECT_ID})

    if(NOT PLATFORM_MAIXCAM)
        message(FATAL_ERROR "Build this app with -p maixcam")
    endif()
    file(COPY "${pnx_opencv_component}/licenses/" DESTINATION "${CMAKE_BINARY_DIR}/licenses/opencv")
    return()
endif()

# 视觉顶层构建时直接链接各库。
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
