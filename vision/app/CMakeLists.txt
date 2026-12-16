cmake_minimum_required(VERSION 3.16)
project(app LANGUAGES CXX)

# 正式 app 组件库：速度发送线程，后续状态机加入同一目标。
add_library(app src/speed_sender.cpp)
target_include_directories(app PUBLIC include ../serial/include)
target_compile_features(app PUBLIC cxx_std_17)
find_package(Threads REQUIRED)
target_link_libraries(app PUBLIC Threads::Threads)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    include(CTest)

    if(BUILD_TESTING)
        add_subdirectory(tests)
    endif()
else()
    add_subdirectory(tools/app-test)
endif()
