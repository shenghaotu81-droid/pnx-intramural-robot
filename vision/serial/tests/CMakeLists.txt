# 各测试共用的协议和配置加载逻辑。
add_library(serial_test_logic STATIC ../src/crc.cpp ../src/codec.cpp ../src/config_loader.cpp)
target_include_directories(serial_test_logic PUBLIC ../include)
target_compile_features(serial_test_logic PUBLIC cxx_std_17)
target_link_libraries(serial_test_logic PRIVATE opencv_core)

add_custom_target(serial_tests)
foreach(test IN ITEMS crc codec parser config_load concurrency)
    set(target "serial_${test}_test")
    add_executable(${target} "${test}_test.cpp")
    target_link_libraries(${target} PRIVATE serial_test_logic)
    add_test(NAME ${target} COMMAND ${target}
             WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_dependencies(serial_tests ${target})
endforeach()

target_link_libraries(serial_config_load_test PRIVATE opencv_core)

# 只给并发测试提供模拟的 MaixCDK 接口，生产库仍使用 SDK。
find_package(Threads REQUIRED)
target_sources(serial_concurrency_test PRIVATE ../src/serial.cpp)
target_include_directories(serial_concurrency_test PRIVATE fake_maix)
target_link_libraries(serial_concurrency_test PRIVATE Threads::Threads)
set_tests_properties(serial_concurrency_test PROPERTIES TIMEOUT 10)
