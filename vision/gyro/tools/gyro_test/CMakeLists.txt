cmake_minimum_required(VERSION 3.18)
set(CMAKE_BUILD_RPATH_USE_ORIGIN TRUE)
include(${SDK_PATH}/tools/cmake/compile.cmake)

# 复用正式部署的 OpenCV 组件和 SDK 兼容头。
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

file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/../../config/gyro.yaml"
    DESTINATION "${CMAKE_BINARY_DIR}/config")
file(COPY "${pnx_opencv_component}/licenses/" DESTINATION "${CMAKE_BINARY_DIR}/licenses/opencv")
