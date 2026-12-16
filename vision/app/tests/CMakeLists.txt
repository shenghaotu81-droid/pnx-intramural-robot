# SpeedSender 周期发送与线程生命周期测试，只依赖标准库，笔记本上跑。
add_executable(speed_sender_test speed_sender_test.cpp)
target_compile_features(speed_sender_test PRIVATE cxx_std_17)
target_link_libraries(speed_sender_test PRIVATE app)

add_test(NAME speed_sender_test COMMAND speed_sender_test
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    