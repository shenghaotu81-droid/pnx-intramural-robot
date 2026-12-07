# Pipeline 双灰度输入与 ROI 精修离线验证

作业录像保留 **1088/1676** 个检出帧，C3 保留 **835/1356** 个检出帧。与改前版本逐帧相比，四角坐标、MARK 位姿和跟踪输出完全一致。此次验证在电脑端完成。以下为 `380995c` 阶段的记录，VPSS 和 VO 的后续实现见 [双通道与显示报告](maixcam-pro-vpss-vo.md)。 [改前实机性能分析](../board/round-1/maixcam-pro-board-profile.md)

## 实现和配置

- `Pipeline::process(work_gray, original_gray, stamp)` 直接接收同一帧、同一视野的两张 `CV_8UC1` Mat。工作图供 MARK 粗检，灰度原图供精修和可选 AprilTag。按两张图的实际宽高和原有半像素公式换算粗角，发布角点及 PnP 标定继续使用原图坐标。 [管线接口](../../../pipeline/include/vision/pipeline.hpp) · [坐标映射](../../../pipeline/include/vision/types/prepared_frame_types.hpp)
- 每个粗四角候选各取一个 ROI。外接框四边各加 `corner.roi_margin_px`（默认 48 个原图像素），再与原图范围求交。只在 ROI 内阈值化、提取外轮廓和拟合，轮廓通过 `findContours` 的偏移直接回到原图坐标。轮廓缺失、触及 ROI 边缘、角片复用或其他拟合错误时丢弃该候选。完整角片仅遇 `NO_LINE_SUPPORT` 时，原有规则继续采用该角的粗位置。 [ROI 分割](../../../pipeline/src/detection/corners/corner_observation.cpp) · [角点发布](../../../pipeline/src/detection/pipeline/decode_stage.cpp)
- `detector.yaml` 移除 `preprocess.work_width/work_height` 并加入 `corner.roi_margin_px`。离线工作尺寸由 `offline.yaml` 的 `work_width/work_height` 提供，推荐 832×624。读入的 BGR 原帧直接转成原图灰度，另一路先缩放 BGR 再转工作图灰度，BGR 原帧保留给叠加。 [离线配置](../../../pipeline/config/offline.yaml) · [离线输入转换](../../../pipeline/src/app/offline/grayscale_input.hpp)
- 当时的板端视觉 App 暂用相同的软件转换，工作图在应用入口取 832×624。等到 VPSS 双输出接入，再将工作尺寸移到 `camera.yaml` 并由相机库读取。此次保留现有相机配置、相机库和显示路径。 [应用入口](https://github.com/shenghaotu81-droid/pnx-intramural-robot/blob/380995c/vision/app/tools/app-test/main.cpp#L79) · [App 更新说明](../../maixcam-app-update.md)

## 回放对照

基线为本分支改前的 `8a8416f`。新旧均在 x86-64 上用 Release、OpenCV 4.6.0 和 AprilTag 3.3.0 构建，按正常离线流程解码全片并关闭叠加。工作图 832×624，原图 1440×1080。使用板端推荐的原图白阈 175、工作图白阈 232、epsilon 4.5、安装映射 `[0,1,2,3]`，AprilTag 白名单为空。作业用仓库的作业相机标定和跟踪配置，C3 用部署工程的实机标定和跟踪配置，各录像的配置在改前改后保持一致。 [推荐检测配置](../../suggestion/detector.suggested.yaml) · [作业标定](../../../pipeline/config/calibration.yaml) · [实机标定记录](../../../../calibration/first-time/report.txt)

| 录像 | 总帧数 | 改前 / 改后 MARK 检出 | 改前 / 改后有效位姿 | 四角最大偏差 |
| --- | ---: | ---: | ---: | ---: |
| `marker_video.avi` | 1676 | 1088 / 1088 | 1088 / 1088 | 0 px |
| `calibration3.mp4` | 1356 | 835 / 835 | 835 / 835 | 0 px |

`detection_replay` 按帧号和物理角序输出角点，改前改后文件逐字节一致。正常离线 runner 写出的 `observations.yaml` 和 `tracks.yaml` 也逐字节一致，涵盖位姿、重投影误差、平移分歧和跟踪更新。`summary.yaml` 中的各项计数和诊断一致。改前的仓库默认阈值 200 / 200、epsilon 2.0 另作对照，工作尺寸同为 960×720 时两段角点文件均一致，检出为 1088 / 543。若仅把该组旧参数的工作图切到 832×624，则为 1088 / 647。复现 835 帧需采用上表的推荐检测配置。 [回放工具用法](../../../pipeline/docs/flow-guide.md#5-输出)

临时对照中，把工作图改成先灰度再缩放会降至 1087 / 834，且共有检出帧也有角点变化。保持原缩放顺序但去掉单角规则会降至 1086 / 793。这两项结果决定了本次保留的像素转换顺序和拟合行为。

Pipeline 的 13 项 CTest 全部通过，包括双灰度输入、非等比工作图、ROI 截断丢检、AprilTag 行步长、离线叠加和跟踪。板端视觉 App 入口通过电脑端 C++17 语法检查。

## 板端下一步

用同一台 MaixCAM-Pro、同一套标定和参数，开显示分别录稳定见 MARK、无 MARK 和运动进出画三组。对比改前版本、本次双灰度 ROI 版本与后续 VPSS 双输出版本。记录工作图缩放、两路灰度转换、ROI 精修、预览和整轮的 P50/P95，以及新帧处理频率。接 VPSS 时核对两图的帧戳、视野、步长和 Y 值域，重点复测贴画边和大目标。20 Hz 对应平均每帧 50 ms，实机常驻的软件缩图和搬运仍需单独验证。 [板测基线与分段计时](../board/round-1/maixcam-pro-board-profile.md)
