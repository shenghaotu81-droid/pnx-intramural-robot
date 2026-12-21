# Pipeline 换轮复位与回归报告

同一进程再次进入兑换区时，主程序在新一轮首帧前调一次 [`Pipeline::reset()`](../README.md#换轮复位)。同一轮短暂丢检、关闭 MARK 或换到 TAG 时，原有逐帧预测和关联规则不变。

## 首帧速度对照

长时间缺测后，新量测能很快纠正位置，速度仍可能受上一轮影响。用[跟踪器](../src/tracking/lifecycle/target_tracker.cpp)、[适配层](../../adapter/src/adapter.cpp)和[控制器](../../controller/src/controller.cpp)做了两组相同输入的主机对照，区别仅在新一轮首帧前是否复位跟踪器。

按 10 Hz 输入 MARK，相机系位置为 (x, 0, 1) m，前两帧 x 为 0 和 0.05 m。随后连续缺测 299 帧，距上次量测 30 s 时重新给静止目标，x 为 0。使用仓库 [tracking.yaml](../config/tracking.yaml)，位姿分歧矩阵取零，adapter 和 controller 使用默认配置，车速和角速度取零。下表给出 FOLLOW 算出的车体系横向指令。

| 换轮处理 | 首帧相机系 x 误差绝对值 | 首帧相机系 x 表观速度 | 首帧 vy | 次帧 vy |
| --- | ---: | ---: | ---: | ---: |
| 保留旧轨迹 | 6.67 × 10⁻¹¹ m | −0.251666 m/s | +0.251666 m/s | −0.000556 m/s |
| 显式复位 | 0 m | 无速度量测 | 0 m/s | 0 m/s |

复位后首个唯一有效位置只建轨，控制器不加速度前馈。第二次成功关联才用本轮两次位置估计初速。以上为构造输入下的指令，未测实车位移。

## 复位范围

- [管线](../src/pipeline/pipeline.cpp)复用检测器、配置和两路开关，清掉 MARK 检测器的帧序记录、G4 状态和两路检测结果。反复调用效果相同。调用方串行处理帧、读取缓存和复位。
- [跟踪器](../include/vision/tracking/target_tracker.hpp)将已有的 `State` 恢复为初始值，清除位置、速度、协方差、初速样本、帧戳和确认状态。没有新增常驻状态、配置项、自动超时或逐帧判断。
- 板端跟随测试和离线程序仍按原方式连续处理帧，无需改调用。主程序另行清除自己保存的命令、目标缓存和动作状态。

## 验证

- 主机 GCC 13.3.0、OpenCV 4.6.0、AprilTag 3.3.0。Release 默认构建和 Debug 关闭工具构建的 CTest 均为 **13/13 通过**。[接口用例](../tests/pipeline/pipeline_api_test.cpp)覆盖连续复位、帧号和时戳重新起算、连续帧号换轮、空帧、重新建轨和确认速度、检测结果清空、开关保留及空 profile。
- 与 `812e014` 对照，不调用复位时用相同配置回放[录像](homework-setup/data/raw/marker_video.avi)的 1676 帧。两次均为 MEASURED 1088、COASTING 588、TRACK_CREATED 1。`observations.yaml`、`tracks.yaml` 和 `overlay.avi` 逐字节一致，`summary.yaml` 仅 `elapsed_s` 不同。
- 用 MaixCAM 部署工程的 C906 参数和 Xuantie RISC-V musl GCC 10.2.0 交叉编译，在临时目录链接板端视觉 App，确认包含两个复位符号。未上板运行。
