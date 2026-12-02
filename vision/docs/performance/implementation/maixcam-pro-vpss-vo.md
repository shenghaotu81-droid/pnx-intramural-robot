# MaixCAM-Pro VPSS 双灰度与 VO 硬件显示

板端工作图和预览的两次软件缩放已移出应用，视觉 App 直接消费相机的双灰度视图。本版通过 MaixCAM RISC-V 交叉编译和链接。开显示超过 20 Hz、双通道实际取帧的同步和 NV21 白阈需在 MaixCAM-Pro 上验收。 [原板测数据](../board/round-1/maixcam-pro-board-profile.md)

## 采集和显示

- 原图和工作图来自同一个 VPSS 组。原图默认 1440×1080，工作图默认 832×624。两路固定 NV21，分别映射 Y 平面并按驱动步长构造 `CV_8UC1`。新增的 `camera.yaml` 工作图宽高用于 VPSS。应用把两张灰度图直接交给 Pipeline。 [相机实现](../../../camera/src/camera.cpp) · [相机配置](../../../camera/config/camera.yaml) · [Sophgo VPSS 数据流](https://doc.sophgo.com/cvitek-develop-docs/master/docs_latest_release/CV180x_CV181x/en/01.software/MPI/Media_Processing_Software_Development_Reference/build/html/6_Video_Processing_Subsystem/Design_Overview.html)
- 主通道由 SDK 初始化。工作通道沿用同组的 VI 输入、帧率和镜像翻转设置。MaixCDK `83f8b8d4` 随附库将原图通道宽向上对齐到 64 像素，1440 可能对应 1472。原图保留前 1440 个可见像素，工作通道的输入裁剪按这片视野反算，预览也使用相同的有效宽高。实机用四边标靶核对该映射以及原标定可否沿用。 [相机实现](../../../camera/src/camera.cpp) · [旧板测与对齐记录](../../resolution-change-impact.md#格式和缓冲怎样影响-vi--vpss)
- 视频层直接提交原图 NV21 描述符，以 `FIT_FILL` 使用 SDK 的 VPSS→VO 硬件缩放。底图仍带颜色。640×480 逻辑屏的文字、框和箭头在独立 BGRA 层原尺寸绘制，保留字号 1.2、线宽 2、边距 8 px 及原有坐标比例。每帧复用画布，清除上一帧的叠加像素。 [显示实现](../../../display/src/display.cpp) · [布局接口](../../../display/README.md) · [MaixCDK 显示文档](https://wiki.sipeed.com/maixcdk/api/maix/display.html#add_channel)

## 两路同步

Sophgo 驱动在线模式中在同一个 VPSS 完成事件内分发各通道输出，使用共同的硬件时间戳和帧号。离线模式下输出继承同一组输入帧的 PTS 和帧号。应用调用的 `GetChnFrame` 按通道出队，驱动在单路缺缓冲或该通道的帧被标记丢弃时可跳过该路。 [在线完成事件](https://github.com/sophgo/osdrv/blob/e3622ff59a71faf2c43c390921fb5544303111d1/interdrv/vpss/common/vpss.c#L2557-L2674) · [离线元数据](https://github.com/sophgo/osdrv/blob/e3622ff59a71faf2c43c390921fb5544303111d1/interdrv/vpss/common/vpss.c#L637-L675) · [分通道出队](https://github.com/sophgo/osdrv/blob/e3622ff59a71faf2c43c390921fb5544303111d1/interdrv/vpss/common/vpss.c#L4553-L4605)

本版初始化时停组，清除 SDK 只开原图时留下的队列，再启用两个通道并启动组。运行时每轮各取一次，下一轮先归还两路帧。板测时单独采样两路的 TimeRef 和 PTS，观察启动、持续运行及显示负载下是否发生单路丢帧。 [双路启动和读取](../../../camera/src/camera.cpp)

## 已完成的验证

| 验证 | 结果 |
| --- | --- |
| 作业录像全片回放 | 1088/1676，角点、位姿与轨迹文件和 `380995c` 逐字节相同 |
| C3 全片回放 | 835/1356，角点、位姿与轨迹文件和 `380995c` 逐字节相同 |
| 主机测试 | Pipeline 13 项、相机配置和叠加绘制各 1 项全部通过 |
| 文字和线框像素对照 | 640×480 及 720×360 下各测完整和精简布局。BGRA 覆到黑底后的颜色像素与旧版绘制逐字节相同 |
| 板端构建 | 使用固定部署工程的 MaixCDK `83f8b8d4`、OpenCV 4.9 与 RISC-V 工具链交叉编译全部 app 源码并链接 |

在 C3 上直接读录像的限幅 Y 平面模拟 NV21，以软件双线性或面积插值近似工作图缩放。沿用白阈 175/232 时，分别只有 791/799 个检出。按限幅换算为 166/215 后，双线性为 832 个检出，角点仍有差异。这组数据只代表录像代理。保留现有离线阈值，板端白阈用实际 VPSS 双通道样本校准。 [离线逐帧基线](pipeline-grayscale-roi.md)

## 板测验收

1. 按已有发布流程安装，更新板上的 `/root/config/camera.yaml`，保留原标定与检测参数作首轮对照。用静止标靶检查彩色底图铺满、四角对齐、文字方向与字号，再移动标靶观察视频和叠加的帧间关系。 [版本更新手册](../../maixcam-app-update.md)
2. 用临时采样程序记录两路 TimeRef、PTS、有效宽高、stride、少量同组 Y 样本及画边的标靶对应点。确认同步和视野后，在板端样本上校准两级白阈，分别核对检出、原图角点和位姿。
3. 开显示各跑约 30 秒，覆盖无 MARK、持续检出和运动进出画。按新输入帧算频率，分别记录双通道取帧、Y 映射、视觉链、视频提交及叠加提交的 P50/P95。有 C 板时另核对发包频率及最大间隔。两次旧软件缩放分别约 110 ms、73 ms，移除后仍须把整轮平均耗时压到 50 ms 内。 [实机基线分段数据](../board/round-1/maixcam-pro-board-profile.md)
