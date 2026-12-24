# 主机测试替换 I2C 接口，沿用生产配置加载和陀螺计算代码。
add_executable(gyro_test gyro_test.cpp ../src/gyro.cpp ../src/config_loader.cpp)
target_include_directories(gyro_test PRIVATE ../include fake_maix)
target_compile_features(gyro_test PRIVATE cxx_std_17)
target_link_libraries(gyro_test PRIVATE opencv_core)
add_test(NAME gyro_test COMMAND gyro_test WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties(gyro_test PROPERTIES TIMEOUT 10)
