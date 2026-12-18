# 串口测试：只链接 serial 库与速度发送线程，不带相机、管线和 OpenCV。

set(vision_dir "${CMAKE_CURRENT_LIST_DIR}/../../../..")

list(APPEND ADD_SRCS
    "${CMAKE_CURRENT_LIST_DIR}/../main.cpp"
    "${vision_dir}/app/src/speed_sender.cpp"
    "${vision_dir}/serial/src/serial.cpp"
    "${vision_dir}/serial/src/codec.cpp"
    "${vision_dir}/serial/src/crc.cpp"
)
list(APPEND ADD_INCLUDE
    "${vision_dir}/app/include"
    "${vision_dir}/serial/include"
)
list(APPEND ADD_REQUIREMENTS vision pthread m)

register_component()
target_compile_features(main PRIVATE cxx_std_17)
