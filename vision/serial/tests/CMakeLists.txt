# 串口库测试：只编笔记本上可运行的纯逻辑。
add_library(serial_test_logic STATIC ../src/crc.cpp ../src/codec.cpp ../src/config_loader.cpp)
target_include_directories(serial_test_logic PUBLIC ../include)
target_compile_features(serial_test_logic PUBLIC cxx_std_17)
target_link_libraries(serial_test_logic PRIVATE opencv_core)

add_custom_target(serial_tests)
foreach(test IN ITEMS crc codec parser config_load)
    set(target "serial_${test}_test")
    add_executable(${target} "${test}_test.cpp")
    target_link_libraries(${target} PRIVATE serial_test_logic)
    add_test(NAME ${target} COMMAND ${target}
             WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_dependencies(serial_tests ${target})
endforeach()

target_link_libraries(serial_config_load_test PRIVATE opencv_core)
