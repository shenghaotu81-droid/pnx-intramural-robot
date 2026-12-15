# Localizer 积分与状态语义测试，只依赖标准库，笔记本上跑。
add_executable(localization_test localizer_test.cpp)
target_compile_features(localization_test PRIVATE cxx_std_17)
target_link_libraries(localization_test PRIVATE localization)

add_test(NAME localization_test COMMAND localization_test
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
