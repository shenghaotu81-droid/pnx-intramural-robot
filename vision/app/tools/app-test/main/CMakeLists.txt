# 跟随测试只用 app 的速度发送线程，入口和检测开关配置留在工具目录。
set(vision_dir "${CMAKE_CURRENT_LIST_DIR}/../../../..")
set(deps_dir "$ENV{PNX_DEPLOY_DIR}/deps")

list(APPEND ADD_SRCS
    "${CMAKE_CURRENT_LIST_DIR}/../src/main.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../src/config_loader.cpp"
    "${vision_dir}/app/src/speed_sender.cpp"
)
list(APPEND ADD_PRIVATE_INCLUDE "${CMAKE_CURRENT_LIST_DIR}/../include")
foreach(module IN ITEMS camera controller adapter serial display)
    file(GLOB sources CONFIGURE_DEPENDS "${vision_dir}/${module}/src/*.cpp")
    list(APPEND ADD_SRCS ${sources})
    list(APPEND ADD_INCLUDE "${vision_dir}/${module}/include")
endforeach()
foreach(module IN ITEMS config detection pose tracking pipeline)
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS
        "${vision_dir}/pipeline/src/${module}/*.cpp")
    list(APPEND ADD_SRCS ${sources})
    list(APPEND ADD_PRIVATE_INCLUDE "${vision_dir}/pipeline/src/${module}")
endforeach()
list(APPEND ADD_INCLUDE
    "${vision_dir}/app/include"
    "${vision_dir}/pipeline/include"
    "${deps_dir}/apriltag/include"
)
list(APPEND ADD_STATIC_LIB "${deps_dir}/apriltag/lib/libapriltag.a")
list(APPEND ADD_REQUIREMENTS vision opencv FFmpeg sophgo-middleware pthread m)

register_component()
target_compile_features(main PRIVATE cxx_std_17)
