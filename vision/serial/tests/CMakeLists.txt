# 各测试共用的协议和配置加载逻辑。
add_library(serial_test_logic STATIC ../src/crc.cpp ../src/codec.cpp ../src/config_loader.cpp)
target_include_directories(serial_test_logic PUBLIC ../include)
target_compile_features(serial_test_logic PUBLIC cxx_std_17)
target_link_libraries(serial_test_logic PRIVATE opencv_core)

add_custom_target(serial_tests)
foreach(test IN ITEMS crc codec parser config_load concurrency action)
    set(target "serial_${test}_test")
    add_executable(${target} "${test}_test.cpp")
    target_link_libraries(${target} PRIVATE serial_test_logic)
    add_test(NAME ${target} COMMAND ${target}
             WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_dependencies(serial_tests ${target})
endforeach()

target_link_libraries(serial_config_load_test PRIVATE opencv_core)

# 并发和动作测试用模拟的 MaixCDK 接口，生产库仍使用 SDK。
find_package(Threads REQUIRED)
foreach(target IN ITEMS serial_concurrency_test serial_action_test)
    target_sources(${target} PRIVATE ../src/serial.cpp)
    target_include_directories(${target} PRIVATE fake_maix)
    target_link_libraries(${target} PRIVATE Threads::Threads)
endforeach()
set_tests_properties(serial_concurrency_test PROPERTIES TIMEOUT 10)
