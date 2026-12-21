# MARK / TAG 检测开关修订报告

对照 `cd91868` 与 `666c65f`，检查配置加载、两路检测开关、跟踪输出和 MaixCAM 部署。

| 检查项 | 修订结果 |
| --- | --- |
| 配置文件 | 程序与模板统一使用 `app-test.yaml`。板端从 `/root/config` 读取，部署工程将该文件与各模块配置一同打包。 |
| 配置键和值 | `mark_enabled` 和 `tag_enabled` 分别使用 `1` 开启、`0` 关闭。省略任一键时该路默认开启。应用启动时读取配置。 |
| MARK 关闭 | 跳过检测，清空上一帧的检测数据，发布带本帧帧号和时间戳的 `NOT_DETECTED`，并保留一条空 MARK 位姿观测。 |
| TAG 关闭 | 跳过检测，清空上一帧的 TAG 角点缓存，本帧无 APRILTAG 位姿观测。TAG 开启后仍需配置白名单，跟随还需要实际边长。 |
| 构建依赖 | 比赛仓目标显式链接 OpenCV `core`。部署仓主组件编译 `src/main.cpp` 和 `src/config_loader.cpp`，并使用应用的 `include/`。 |

跟踪器每帧按配置的来源消费观测。当前板端使用 MARK 量测，缺测时已建轨继续预测，不按时间自动清轨。500 ms 是应用层的跟随门槛。FOLLOW 优先使用 500 ms 内有位置量测的 MARK，随后才使用有米制位置的 TAG。 [管线接口](../../../../pipeline/README.md#按帧调用库接口) · [目标选择与平移保护](../README.md#目标选择)

AprilTag 使用 `quad_decimate=8` 提取四边形，沿原图精修边缘并解码。首装和升级指南已同步配置与构建步骤，对外统一称为「板端视觉 App」。开发者说明保留源码和配置路径，历史报告的入口引用固定到对应版本。 [AprilTag 实现](../../../../pipeline/src/pose/tag/tag_detector.cpp#L30) · [首装指南](../../../../docs/maixcam-app-first-build.md) · [升级指南](../../../../docs/maixcam-app-update.md)

## 验证

- 用 OpenCV 4.6.0 运行实际配置加载器。仓库模板、四种开关组合、分别省略任一键的情况全部通过。 [配置模板](../config/app-test.yaml)
- 主机 Release 构建及管线 CTest **13/13 通过**。`pipeline_sequence` 覆盖 MARK 关闭时帧戳、空观测和 COAST，以及恢复后的量测更新。`pipeline_tag_no_profile` 覆盖 TAG 关闭时清缓存、MARK 继续检测，以及 MARK 关闭后 TAG 恢复。 [管线回归用例](../../../../pipeline/tests/pipeline/pipeline_api_test.cpp)
- 部署仓使用 MaixCDK `83f8b8d4`、OpenCV 4.10.0 RVV 和 AprilTag 3.4.5 交叉构建通过，生成 RISC-V musl ELF。用 SDK 打包到临时目录，核对可执行文件、十份 YAML、八个 OpenCV 共享库和许可证。包内检测配置与仓库模板逐字节一致。
- 实机启动、跟随和 TAG 降采样后的识别距离待板端验证。
