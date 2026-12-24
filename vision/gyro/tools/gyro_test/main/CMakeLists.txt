# 测试工具独立构建，复用陀螺读取和配置加载。
set(gyro_dir "${CMAKE_CURRENT_LIST_DIR}/../../..")
list(APPEND ADD_SRCS
    "${CMAKE_CURRENT_LIST_DIR}/../main.cpp"
    "${gyro_dir}/src/gyro.cpp"
    "${gyro_dir}/src/config_loader.cpp"
)
list(APPEND ADD_INCLUDE "${gyro_dir}/include")
list(APPEND ADD_REQUIREMENTS vision peripheral opencv pthread m)

register_component()
target_compile_features(main PRIVATE cxx_std_17)
