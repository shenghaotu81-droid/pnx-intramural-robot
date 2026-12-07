# 航向有界重捕实施报告

第二步已完成代码、主机回放和 MaixCAM 交叉编译。固定机位的 2917 帧回放中，有 yaw 却连续拒收的最长时段从 **2.018 s 降至 0.245 s**，原来连续拒收的 40 帧均被采用。两轴平移指令与归档基线逐帧一致。 [实地分析](../field/maixcam-pro-field-data-analysis.md#再改-controller-的-yaw-重捕) · [生产控制器逐帧输出](../field/data/yaw_reacquisition_production_replay.csv)

## 实现与配置

门内量测继续走 EMA。越门限的读数必须连续三帧两两一致，第三帧开始沿最短角方向向本帧量测推进。滤波器先用新读数检查当前整个窗口，再滑动三槽数组。读数走散时从本帧重新计数，缺测或回到门内清窗。确认后把本次 EMA 的误差限制为 `gate_threshold`，默认单步上限为 `0.5 × 0.17 = 0.085 rad`（4.87°）。首次有效量测直接初始化。生产实现每帧最多比较三个历史读数，窗口在滤波器内复用。 [方案与实例](../../../controller/docs/yaw-reacquisition-plan.md) · [YawFilter 实现](../../../controller/src/yaw_filter.cpp)

`controller.yaml` 仅新增 `yaw_filter.reacquire_spread_rad: 0.05`，单位为 rad。旧配置缺少该键时使用同一默认值，保留板上已有增益与门控配置。三帧确认和步长公式固定在算法内。 [配置模板](../../../controller/config/controller.yaml) · [应用更新说明](../../maixcam-app-update.md)

应用把相机读帧的单调微秒时戳传给 `Controller::update`，与同帧传给 Pipeline 的时戳一致。`YawFilter` 在采用量测时保存该时刻，包括初始化、门内 EMA 和有界重捕。拒收或缺测保留旧时刻，`reset()` 清空。`Controller::last_accepted_yaw_us()` 返回可选时刻，原调用仍可省略时戳，未初始化或最近一次采用的量测未带时戳时返回空值。以后 G3 可用同一时钟计算航向年龄。 [控制器接口](../../../controller/include/controller/controller.hpp) · [应用入口](https://github.com/shenghaotu81-droid/pnx-intramural-robot/blob/363acff/vision/app/tools/app-test/main.cpp#L116)

## 验证结果

以固定机位记录里的 G4 输出、名义姿态和时戳为输入，使用实地 Adapter 外参和正式编译的 Adapter、Controller 复跑 FOLLOW。回放沿用自车零速和目标期望航向 0。逐帧从生产 getter 读取采用时戳，从指令按航向增益反算平滑角。 [输入与列定义](../field/data/README.md)

| 指标 | 改前 | 改后 |
| --- | ---: | ---: |
| 有 yaw 的输入帧 | 1691 | 1691 |
| 已采用的 yaw | 1179 | 1625（含 28 次限步更新） |
| 有 yaw 仍拒收 | 512 | 66 |
| 最长连续有 yaw 仍拒收 | 2.018 s（2376–2415 帧） | 0.245 s（2220–2224 帧） |
| 2376–2415 帧的拒收数 | 40 | 0 |
| 含缺测的最长航向保持 | 13.670 s | 2.449 s（1811–1872 帧） |
| 相邻均有 yaw 时的平滑角步长 P95 | 2.23° | 2.96° |

拒收和保持时长用该段前一帧至末帧的读帧时戳差。改后最大单步包角为 0.085 rad，2917 帧的采用时戳与方案回放的采用序列一致。生产平滑角与方案回放最大差约 `1.0 × 10⁻¹³ rad`。现有板端 YAML 和带新字段的仓库模板输出逐字节相同。 [方案回放](../field/data/yaw_realign_follow_replay.csv) · [生产回放](../field/data/yaw_reacquisition_production_replay.csv)

- 主机 Controller CTest **8/8** 通过。新增回归覆盖三帧确认、逐帧限步、窗口走散、缺测、复位、跨 ±π、门限等号和采用时戳，配置测试覆盖默认值及显式覆盖。 [测试入口](../../../controller/tests/README.md)
- 使用 MaixCDK 的 MaixCAM Release 工具链编译并链接应用入口，产物为 RISC-V ELF。

## 上板验收

用已知角度分别做门内小转角、跨门限阶跃和遮挡后重现，记录参考角、原始 yaw、平滑 yaw、航向采用时戳与角速度指令。核对第三个一致量测开始推进、后续单步上限、缺测时采用时戳保持，并对照参考角计算收敛时间和实际误差。这批回放评估的是采用行为与指令连续性，实地记录没有独立航向真值。最长 2.449 s 保持来自缺测，重捕要等新量测到达。第三步已在测试入口落实 FOLLOW 的平移量测年龄保护。 [FOLLOW 平移实施与验收](follow-translation-freshness.md)
