# 正式主程序的配置、速度计算和阶段判断，不引入板端入口及硬件依赖。
add_executable(main_test main_test.cpp)
target_link_libraries(main_test PRIVATE app)
add_test(NAME main_test COMMAND main_test
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties(main_test PROPERTIES TIMEOUT 10)

# 动作库按帧调用公开接口，配置样例从本目录读取。
add_executable(actions_test actions_test.cpp)
target_link_libraries(actions_test PRIVATE app)
add_test(NAME actions_test COMMAND actions_test
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties(actions_test PROPERTIES TIMEOUT 10)

# SpeedSender 周期发送与线程生命周期测试，只依赖标准库，笔记本上跑。
add_executable(speed_sender_test speed_sender_test.cpp)
target_compile_features(speed_sender_test PRIVATE cxx_std_17)
target_link_libraries(speed_sender_test PRIVATE app)

add_test(NAME speed_sender_test COMMAND speed_sender_test
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

set_tests_properties(speed_sender_test PROPERTIES TIMEOUT 20)

# 仅 Linux 主机用系统动态链接接口注入线程创建错误，不影响生产库和通用测试。
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING)
    add_executable(speed_sender_start_test speed_sender_start_test.cpp)
    target_link_libraries(speed_sender_start_test PRIVATE app ${CMAKE_DL_LIBS})
    add_test(NAME speed_sender_start_test COMMAND speed_sender_start_test)
    set_tests_properties(speed_sender_start_test PROPERTIES TIMEOUT 10)
endif()
