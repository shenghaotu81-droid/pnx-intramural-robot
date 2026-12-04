# MARK 粗检鲁棒性实施

这版替换了检测器的逐片拓扑和粗角归属复核，从白片组提出候选四边形，在 81×81 的工作灰度方片中用一条亮暗判据确认三长 L 和一短 M。生产管线复跑的 12 份 CSV 与确认过的 `warp_shared_contrast` 原型逐字节一致。后续的四片局部成框沿用这条判据。 [实地复盘与门槛推导](../field/maixcam-pro-field-data-analysis.md#第一步先找四边形再按归一后的-mark-布局验真) · [归档校验值](../field/data/coarse_warp_contrast_replay.csv) · [板外亮片排除实施](pipeline-mark-clutter.md)

## 实现与依赖

- 邻接分组沿用轴向排除和未访问组件下标链，求组边框时同时合并每个成员的外接框。参与凸包的白片各轴至少达到组对应边长的 1/20，取现有探针序列中第一个四点结果。 [当时的白片分组与成框](https://github.com/shenghaotu81-droid/pnx-intramural-robot/blob/dde9ad9d8c34d078e6ceb0e389706cde382c0aaf/vision/pipeline/src/detection/geometry/match_quad.cpp#L93)
- 每个候选只透视归一一次。白臂、暗区、短 M 凹口和暗间隙通过 Mat 子区读均值和方差，统一以亮暗差超过合并标准差为通过条件。粗角按现有像素中心换算交给原图 ROI 拟合，安装角点排列和 PnP 沿用现有流程。 [当时的布局验真](https://github.com/shenghaotu81-droid/pnx-intramural-robot/blob/dde9ad9d8c34d078e6ceb0e389706cde382c0aaf/vision/pipeline/src/detection/geometry/match_quad.cpp#L27) · [原图精修流程](../../../pipeline/docs/flow-guide.md#2-detection从当前帧得到真实四角)
- `Detector::Impl` 按实例复用 6561 字节的归一灰度方片，工作图和原图均借用已有像素。归组成员与凸包临时向量在同一帧的候选之间复用。删除仅供旧逐片判据使用的 `contour_topology.hpp`。算法和内部接口净减 109 行，计入新增回归后 C++ 源码及头文件净减 85 行。现有 OpenCV 模块、CMake 和部署配置可直接使用。 [缓冲持有](../../../pipeline/src/detection/pipeline/detector.cpp#L23)

## 验证结果

主机以 OpenCV 4.6.0 做 Release 构建，CTest **13/13** 通过。粗匹配的 **8 项**用例包含新增的合成远距与大偏角回归，两种投影都能复现改前的粗检失败。新代码各角与真值的误差均小于 3 个原图像素。 [投影回归](../../../pipeline/tests/detection/geometry/match_quad_test.cpp#L51)

板端配置回放使用 832×624 工作图、粗白阈 232、原图白阈 175、组凸包简化基准 4.5。实验录像按源帧 PTS 回放，原生 Y 图直接作为双灰度输入。

| 素材 | 帧数 | 生产 MARK 检出 |
| --- | ---: | ---: |
| 作业录像 | 1676 | 1088 |
| C3 | 1356 | 835 |
| 八段实地手持录像 | 4342 | 3739 |
| 固定机位原生双路 Y | 15 | 13 |
| 文件列表及聊天界面原生 Y | 8 | 0 |

作业、C3 的角点、位姿及跟踪也和本轮改动前逐字节一致。手持录像的 63 帧远距缺口、30 帧大偏角和四帧已知回归全部检出。源码通用配置 200 / 200 / 2.0 的 12 份回放也与对应原型逐字节一致，板端继续用已经调好的参数。 [三个窗口与四角](../field/data/coarse_robustness_windows.csv) · [配置对照](../field/data/follow_detection_ab.csv)

## 主机耗时与上板验收

预先提取同一工作图的轮廓，在主机单线程交替执行改前与改后的粗匹配及 ROI 精修。每帧各保留 31 次，表中取每帧 P95 的中位数。实地原生图在新链路有更多帧进入精修，密集文字的邻接扫描继续占主要成本。 [生产粗检主机计时](../field/data/coarse_warp_production_cost.csv)

| 原生 Y 样本 | 改前 | 改后 |
| --- | ---: | ---: |
| 实地 15 帧 | 0.054 ms | 0.093 ms |
| 密集文字 8 帧 | 10.62 ms | 10.87 ms |

MaixCDK `83f8b8d4` 交叉编译并链接成功，产物经 ELF 头核对为 RISC-V 64 位。在仓外用部署仓库的工程和现有依赖复编，SDK 后处理仅裁剪隔离目录里的动态库副本。 [版本更新说明](../../maixcam-app-update.md)

按比赛安装高度及固定俯仰上板，在近距、远距和偏角三个窗口对拍 MARK 与相近投影尺寸的 AprilTag。用源帧 PTS 比较完全可见段的覆盖、最长缺口和误检，并测开渲染时的整轮耗时。当前证据覆盖主机回放和交叉构建，比赛工作区覆盖与 MaixCAM-Pro 实机帧率留待这次验收。 [工作区与剩余边界](../field/maixcam-pro-field-data-analysis.md#先改粗匹配的小尺度轮廓)
