# MaixCAM-Pro MARK 跟随性能的桌面初步调查

这份报告写于分段板测之前，记录电脑端录像回放、临时原型和当时对板端瓶颈的初步判断。以下实机帧率来自现场观察或既有采集项目。逐帧板端实测及更新后的改动顺序见 [MaixCAM-Pro 实机性能分析](../board/round-1/maixcam-pro-board-profile.md)。

## 结论

- **先测并缩减原图角点精修。** 在三段录像的桌面回放中，这是有粗匹配后新增的主要 CPU 支出。动态片 C3 的已检出帧上，先用外接矩形跳过无关轮廓，再只处理粗四角周围的原图区域，精修从 **1.140 ms 降到 0.230 ms**，整条桌面 CPU 路径从 **2.955 ms 降到 1.996 ms**。三段共 3,706 帧的检出、诊断、首个四边形、名义平移和 `MEASURED` 标志与基线一致。ROI 尚需补画边、遮挡和反光场景。
- **同时定位常驻开销。** 现场有 MARK 约 3 Hz、未检出时最高约 10 Hz，对应约 333 ms 和 100 ms 一轮。目标 20 Hz 以上，每轮平均要压到 50 ms 以内。即使省掉命中后多出来的全部处理，未检出时的现场速度也还有一倍差距。首轮板测应单独量相机阻塞读取、工作图缩放与分割、串口轮询、绘制和 SDK 推屏。
- **优先保留 1440×1080 原图和现有标定。** 直接缩小工作图在桌面能省 CPU，但有实际漏检和位姿偏移。板端如果证实像素搬运昂贵，先试 RGB888 采集到 RGB888 推屏，或试原生灰度取帧。PnP、卡尔曼和控制律留在原位。桌面结果给出了优化顺序，MaixCAM-Pro 上各阶段的毫秒数、最终能否到 20 Hz 以上仍需实测。

现场帧率来自首版视觉 App 的屏幕观察。本次基于分支 `fix/vision-performance` 的 `9d052bf` 和 MaixCDK `83f8b8d456813932526601a40757bdafe452e718`，用固定部署仓库中当前打包的参数复现桌面算法路径。MaixCAM-Pro 的 Linux 主核为 1 GHz RISC-V C906，内存 256 MB，屏幕为 640×480。桌面 CPU 耗时与板端墙钟耗时的口径不同。 [首版主循环](https://github.com/shenghaotu81-droid/pnx-intramural-robot/blob/9d052bf/vision/app/tools/app-test/main.cpp#L47) · [Sipeed 硬件规格](https://wiki.sipeed.com/hardware/en/maixcam/maixcam_pro.html#51-maixcam-pro-hardware-specifications)

## 1. 现有路径为何会随 MARK 入画变慢

主循环依次读帧、跑管线、轮询串口、算并发速度、绘制和推屏。`loop_hz` 在两次读帧成功返回之间取间隔，对其倒数做指数平滑并取整显示。它包含上一帧的计算、串口和推屏，加上下一帧的读取时间。观察到的 3 Hz 因此可以暴露整轮变慢，仍需拆开计时来定位具体调用。各场景的光照、曝光和背景也可能不同，约 233 ms 的表面差值只能作为配对测试的线索。 [循环计时](https://github.com/shenghaotu81-droid/pnx-intramural-robot/blob/9d052bf/vision/app/tools/app-test/main.cpp#L64) · [屏显取整](../../../display/src/render.cpp#L89)

| 阶段 | 源码与开销 |
| --- | --- |
| 工作图粗检，每帧执行 | 本地首版包是 1440×1080 BGR888 输入、832×624 工作图，先将三通道缩小，再转灰度、阈值 232、找外轮廓，然后以三 L 加一短 M 匹配。分组循环最坏为二次复杂度，亮斑很多时应记录工作图连通片数。 [缩放](../../../pipeline/src/detection/preprocess/preprocess.cpp#L7) · [工作图分割](../../../pipeline/src/detection/geometry/geometry_observation.cpp#L7) · [现行分组](../../../pipeline/src/detection/geometry/match_quad.cpp#L217) |
| 原图精修，有粗匹配才执行 | `OriginalContourIndex` 初次被查询时才将整张原图转灰度，以阈值 175 二值化，再用 `RETR_EXTERNAL + CHAIN_APPROX_NONE` 保存完整边界。一次分割由整帧共享，但每个粗角仍以 `pointPolygonTest(..., true)` 查所有合格轮廓，再在选中角片的两条边上拟合直线。开销随原图像素数、阈值后的总轮廓长度及粗角个数增加。 [原图分割和最近轮廓](../../../pipeline/src/detection/corners/corner_observation.cpp#L12) · [直线拟合](../../../pipeline/src/detection/corners/corner_edge_fit.cpp#L35) · [OpenCV 轮廓距离实现](https://github.com/opencv/opencv/blob/4.9.0/modules/imgproc/src/geometry.cpp#L97) |
| 位姿、跟踪和控制 | 无检出时 PnP 入口直接返回空观测。检出后每个候选用四点 IPPE 并复核候选位姿，跟踪随帧推进。板端配置的 Tag 白名单为空，AprilTag 检测器未创建。 [管线调用](../../../pipeline/src/pipeline/pipeline.cpp#L18) · [PnP](../../../pipeline/src/pose/estimation/pose_estimator.cpp#L17) |
| 相机、串口和显示，每帧执行 | 当前配置请求 30 fps、单缓冲。相机阻塞读帧。串口在视觉处理之后反复 `poll()`，再发送一次速度。显示用原图另做一次缩放至 640×480，画叠加、转换格式后同步调用 SDK 推屏。 [相机封装](../../../camera/src/camera.cpp#L72) · [串口调用](https://github.com/shenghaotu81-droid/pnx-intramural-robot/blob/9d052bf/vision/app/tools/app-test/main.cpp#L75) · [显示调用](../../../display/src/display.cpp#L41) |

## 2. 桌面回放的证据和初步改法

在 x86_64 WSL2、i9-14900HX、GCC 13.3 和 OpenCV 4.6.0 上用 C++17、`-Os -DNDEBUG` 编译临时回放程序。OpenCV 设为单线程，进程固定到一个逻辑 CPU。逐帧解码 BGR 后才开始计时。依次调用本分支的预处理、工作图分割、粗匹配、角点解码、PnP、跟踪、adapter/controller 及 640×480 `display::render()`，另量一次屏幕缓冲的 BGR→RGB 作为格式转换参考。相机驱动、UART、VO 推屏和实际控制板反馈均不在该桌面计时内。主表用 `CLOCK_THREAD_CPUTIME_ID` 衡量当帧调用的 CPU 时间，丢弃前 20 帧热身，P95 取最近秩。另跑 `steady_clock`，动态片基线检出帧整段为 **2.821/10.814 ms**（中位数/P95），WSL 墙钟尾部波动明显，不能用其尾延迟推导板端抖动。

回放使用 `../pnx-maixcam-app/config/` 中的实际部署副本。检测参数为 `832×624 / 原图阈值 175 / 工作图阈值 232 / epsilon 4.5`，四角次序为 `[0,1,2,3]`。标定尺寸 1440×1080，模型为 80 mm MARK。三段均按容器 FPS 生成递增时间戳，精度对照覆盖包括热身在内的所有帧。下表中的检出数来自本次基线，与此前双视频调参报告的可比结果一致。 [推荐检测参数](../../suggestion/report.md) · [作业录像清单](../../../pipeline/docs/homework-setup/data/raw/MANIFEST.md)

| 素材 | 内容 | 帧数 / 基线检出 | 视频 SHA-256 前 12 位 |
| --- | --- | ---: | --- |
| `calibration/first-time/data/raw/calibration2.mp4` | C2，静态 MARK | 674 / 674 | `fff7671b78eb` |
| `calibration/first-time/data/raw/calibration3.mp4` | C3，运动、出入画 | 1,356 / 835 | `3b172a323167` |
| `vision/pipeline/docs/homework-setup/data/raw/marker_video.avi` | 作业旧录像，用于交叉检验 | 1,676 / 1,088 | `aa1219a7a7b7` |

### 动态片 C3 基线分段

单位为桌面 CPU 毫秒，单元格为中位数 / P95。总时间先逐帧求和再取分位数。热身后有 815 帧检出、520 帧无粗匹配、另有 1 帧精修未通过。

| 阶段 | 有检出 | 无粗匹配 |
| --- | ---: | ---: |
| BGR 缩成工作图 | 0.691 / 0.915 | 0.685 / 0.857 |
| 工作图灰度、阈值、轮廓和包装 | 0.272 / 0.411 | 0.245 / 0.356 |
| 粗匹配 | 0.039 / 0.094 | 0.007 / 0.054 |
| 原图角点精修 | **1.140 / 1.513** | 0.001 / 0.001 |
| PnP | 0.056 / 0.079 | 0.002 / 0.003 |
| 跟踪 | 0.031 / 0.046 | 0.019 / 0.027 |
| adapter + controller | 0.001 / 0.002 | 0.001 / 0.001 |
| 屏幕缩放和绘制 | 0.619 / 0.824 | 0.593 / 0.795 |
| 屏幕尺寸的 BGR→RGB | 0.052 / 0.117 | 0.060 / 0.118 |
| **上述 CPU 阶段合计** | **2.955 / 3.654** | **1.651 / 2.038** |

已检出帧的精修内部，原图转灰度、阈值化、查全图轮廓、四角查最近轮廓的中位数分别为 0.383、0.106、0.370、0.183 ms。原图轮廓数中位数为 176，四角距离查询合计遍历约 47,064 个顶点。工作图轮廓数中位数只有 12，P95 为 17，所以这段对粗匹配二次复杂度的压力有限。强反光、高纹理背景应拿板上真实样本单独分组。

### 原型 A/B 结果

同一源码的临时副本中只改变下表指定部分。工作图尺寸实验保留 1440×1080 相机帧，白阈不变，按新旧工作图宽度比缩放 `approximation_epsilon`。漏检为相对原始 832×624 基线少掉的帧数。角点误差是共同单检出帧上同序号角点的像素距离。

| 改法 | C3 已检出帧总 CPU 中位数 / P95 | C3 检出 | 相对漏检 C3 / 旧片 | C3 角点距离 P95 / 最大 |
| --- | ---: | ---: | ---: | ---: |
| 基线 832×624 | 2.955 / 3.654 ms | 835 | 0 / 0 | 0 / 0 px |
| 外接矩形剪枝 + 粗匹配平方距离 | 2.813 / 3.480 ms | 835 | 0 / 0 | 0 / 0 px |
| 上一行 + 原图 ROI 精修 | **1.996 / 2.457 ms** | **835** | **0 / 0** | **0 / 0 px** |
| 先转原图灰度，共用灰度缓存 | 2.314 / 2.845 ms | 834 | 1 / 1 | 0.000 / 0.729 px |
| 720×540 工作图 | 2.464 / 3.105 ms | 832 | 3 / 0 | 0.374 / 15.273 px |
| 640×480 工作图 | 2.628 / 3.329 ms | 828 | 7 / 22 | 0.454 / 13.253 px |
| 480×360 工作图 | 2.326 / 2.962 ms | 828 | 7 / 54 | 0.565 / 14.013 px |

- **外接矩形剪枝。** 预存整数轮廓的外接矩形。先用与 `pointPolygonTest` 一致的 float 查询点算到包含全部轮廓点的矩形下界。该下界严格大于当前最好距离时跳过，保持原遍历顺序和同距离的选择规则。C3 的查询顶点中位数由 47,064 降到 12,244，CPU 查询由 0.183 降到 0.050 ms。单独的桌面墙钟 A/B 也看到查询中位数 0.178→0.048 ms。把粗匹配的 `hypot(dx,dy) <= span` 改成平方比较，在这些录像上的单独收益很小。组合原型在三段录像保持全部输出。
- **原图 ROI。** 用本帧所有粗四角的外接矩形向四边各补 **48 原图像素**并夹到图像范围，然后只在这个区域灰度化、分割和找轮廓。`findContours` 的 `offset` 将轮廓带回原图坐标。C3 已检出帧原图处理面积中位数从 1,555,200 降到 215,718 像素，约为原来的 14%。精修中位数下降约 80%，C3 的整条桌面 CPU 路径下降约 32%。C2 和旧录像的已检出帧总 CPU 中位数也分别由 2.864 降到 1.900 ms、由 3.186 降到 1.769 ms。三段输出一致，角点及名义平移分别按小数点后 8 位比较。
- **灰度先行。** 把一次原图灰度缓存同时交给粗匹配和精修。粗匹配改为单通道缩放，精修复用已算好的灰度。这与当前先缩 BGR、再转灰度的舍入顺序不同，C3 和旧片各少一帧，C2 仍为 674/674。这个实验支持优先验证单通道数据路径。直接从板端取 Y 平面时需要用实机画面验证两个白阈。若 ROI 已大幅缩减精修范围，也要重新衡量先做整图灰度的收益。
- **工作图降尺寸。** 720×540 在桌面比 640×480 更省缩放 CPU，说明单测像素数不足以预测不同缩放比例的耗时。大幅降尺寸虽然进一步省像素，但使粗角、角片简化和同帧位姿变化。C3 的 480×360 在共有检出上最大平移差约 10.3 mm，旧片约 23.9 mm。这些是相对基线的变化，录像缺少逐帧米制真值。优先优化原图范围，缩工作图时应重新调参与回归。
- **编译级别。** 本地板端构建缓存是 `CMAKE_BUILD_TYPE=MinSizeRel`，应用目标带 `-Os -DNDEBUG`。桌面同程序将自有 C++ 源码切成 `-O3` 后，C3 已检出帧墙钟中位数为 2.878 ms，`-Os` 为 2.821 ms。两组在 WSL 有尾延迟波动，且共用同一桌面 OpenCV，未看到值得优先实施的加速。板端可在确认热点后单独做 `-O2` 或 `-O3` A/B。

ROI 原型只覆盖这三段录像。最初曾建议保留全图后备路径，现行实现按性能要求在 ROI 失败时丢弃候选。还要测试大的外轮廓跨出 ROI 后改变 `RETR_EXTERNAL` 的层级关系、两个角错误复用同一分量以及候选贴画边的情况。这些问题可能在 ROI 内已有局部解时发生，简单检查拟合是否成功覆盖不了。 [现行实现与逐帧回归](../implementation/pipeline-grayscale-roi.md) · [OpenCV 轮廓偏移与检索模式](https://docs.opencv.org/4.9.0/d3/dc0/group__imgproc__shape.html)

## 3. 板端路径的高收益候选

| 若板上测到这一段占主导 | 修改建议和验证 |
| --- | --- |
| **VPSS 取帧或 BGR 拷贝、换序** | SDK 的 `FMT_BGR888` 实际让 VPSS 出 RGB888，`read()` 分配 `Image`，然后用逐像素循环换红蓝通道。1440×1080 每张像素数据约 4.45 MiB。仓库把 SDK 的缓冲浅包装成 `Mat`，这只能省掉封装层额外复制。先对比同分辨率 RGB888，SDK 在这个分支走 `memcpy`。相应地让粗检和精修用 `COLOR_RGB2GRAY`，屏幕也交 RGB888，彩色叠加按 RGB 重配。再试 SDK 原生 `FMT_GRAYSCALE`，该路径从 NV21 的 Y 平面复制，像素约 1.48 MiB，检测直接使用单通道。验证 Y 值域、白阈、画面方向和内参适用性，再决定采用哪条。 [SDK 取帧与换序](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/vision/port/maixcam/maix_camera_mmf.cpp#L1027) · [相机包装](../../../camera/src/camera.cpp#L72) |
| **缩图、绘制或 SDK 推屏** | 分开量 OpenCV `render()` 和 `Display::show()` 内的色序转换、MMF 提交。默认 SDK 接收 RGB888、灰度或 NV21 等格式，BGR888 要先转 RGB888，再进入 `mmf_vo_frame_push_with_fit`。先将输入与显示颜色布局对齐并复用屏幕缓冲。若仍慢，再试独立 VPSS 小图预览或原生 `Camera::pop()` → `Display::push()` 的视频面，同时验证文字/框如何叠加及帧所有权。若开启 MaixVision 模式，SDK 的显示入口还有图传分支，可能压缩 JPEG。用板端本地启动器做基线，并单列远程图传试验。 [SDK 显示入口](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/vision/src/maix_display.cpp#L186) · [VO 推屏](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/vision/port/maixcam/maix_display_mmf.hpp#L328) · [图传压缩](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/vision/src/maix_image_trans.cpp#L479) |
| **串口排空** | 115200 波特率下，SDK 当前在 RX 读空后每次可能额外等约 2.85 ms。应用为取一条消息反复调用 `poll()`，解析器已有积压时也可能再次读 UART。先量每帧 `poll` 次数和合计时间，比较断开 C 板、连接并回传速度两组。如果累计明显，改为每轮读取一次，再从已有缓冲连续解析，或将 UART 服务放到独立固定节拍。保留模式事件及 ACK 的顺序，周期速度反馈可取最新一条。 [SDK UART 等待](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/peripheral/port/linux_common/maix_uart.cpp#L503) · [项目轮询](https://github.com/shenghaotu81-droid/pnx-intramural-robot/blob/9d052bf/vision/serial/src/serial.cpp#L141) |
| **全帧像素操作仍超过预算** | 优先在 VPSS 输出工作图并保留原图供 ROI 精修，单独验证两个通道的时间戳、裁切、缩放映射和实际带宽。若需要降低采集分辨率，先试已有出图依据的 1280×960，按实际取景重新核对标定和画面，而后测角点、PnP 与可跟踪距离。更换 OpenCV 构建只在单算子热点明确后进行。 [SDK VPSS 通道配置](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/vision/port/maixcam/maix_camera_mmf.cpp#L848) · [分辨率对照](../../resolution-change-impact.md) |

### 旁证及其适用范围

- **本仓库已有板端采集记录。** `capture_cpp` v1.3.0 在 1440×1080、NV21、单缓冲、硬件录像与独立低频预览的路径上实测 **25.11 fps**。软件帧间隔 P95 为 **47.672 ms**，VPSS 取帧中位数 **37.285 ms**，398 次 UI 重绘的非零样本中位数 **14.138 ms**。这说明该类硬件与分辨率曾能超过 20 fps，也说明同步 UI 可能花掉一部分每帧预算。采集等待可以与计算及显示重叠。该试验的像素格式、软件架构和预览频率与 `app_test` 不同，不能把其阶段耗时直接加到当前循环上。 [采集实机验收](../../../tools/capture_cpp/docs/board-acceptance-v1.3.0.md) · [采集统计原始输出](../../../tools/evidence/capture_cpp/v1.3.0/profile.txt)
- **OpenCV 的线程与向量路径需要实机核实。** 本机 SDK 缓存的 OpenCV 4.9.0 自报并行框架为 OpenMP，CPU 基线栏未列 RVV。先在板上记 `cv::getBuildInformation()` 和线程数，比较默认设置与启动时 `cv::setNumThreads(1)`，必要时再单测 `OMP_NUM_THREADS=1`。芯片有 C906 和旧版向量扩展的工具链选项，实际装载库、运行内核及算子是否走向量路径要分别核对。OpenCV 的 RISC-V 指南区分 RVV 0.7.1 与 1.0，给出了其他 C906 开发板的实现。Lichee Pi 4A 的独立研究也验证了针对其预处理做 RVV 的可能性，那块板是 C910，指标不能外推到这里。 [OpenCV 线程 API](https://docs.opencv.org/4.9.0/db/de0/group__core__utils.html) · [OpenCV RISC-V 指南](https://github.com/opencv/opencv/wiki/OpenCV-RISC-V) · [Lichee Pi 4A 研究](https://www.ispras.ru/proceedings/docs/2025/37/5/isp_37_2025_5_157.pdf)
- **硬件和流水线优化要选对应路径。** Sipeed 文档说明常规 OpenCV Mat 运算主要靠 CPU，Maix 的部分相机与显示接口才利用专用硬件。官方双缓冲示例利用 CPU 和 NPU 的并行来隐藏等待，对本项目的启发是先让采集、VO 或 UART 与算法重叠。当前 MARK 管线是 CPU 图像处理，线程并行的效果取决于能重叠的 I/O 时间和 C906 上的 CPU 竞争。若将显示拆出主循环，只保留最新一帧，并传递有独立生命周期的屏幕图或原生帧。当前相机 `Mat` 视图在下一次 `read()` 开始即失效。 [Sipeed 的 OpenCV 说明](https://wiki.sipeed.com/maixpy/doc/en/vision/opencv.html) · [官方双缓冲案例](https://wiki.sipeed.com/maixpy/doc/en/vision/dual_buff.html) · [相机帧借用约定](../../../camera/include/camera/camera.hpp#L15)

## 4. 下一轮板测与改动顺序

1. **先做带分段计时的当前版本。** 保持相机、配置、SDK 和板端运行方式一致，同一光照和背景先拍静止且完整的 MARK，然后移走目标，再测真实移动和反光杂景。每组取稳态约 30 秒。以 `steady_clock` 量墙钟，在热点上加线程 CPU 时间，分别统计 `camera.read`、粗检三段、原图精修的灰度/阈值/轮廓/距离查询、PnP/跟踪、`poll/send`、`render`、`show`。同时记粗匹配数、原图轮廓顶点数、`poll` 次数、错误和帧号。日志存内存定期汇总，避免每帧写盘干扰结果。
2. **测每帧都要付出的开销。** 在同一场景同一固件上对照完整循环、暂跳过推屏、仅读相机、连接 C 板并开启反馈。若读取居首，再拆 VPSS 等待与映射、像素换序。默认阻塞读取超时约为 3 个请求帧周期，在 30 fps 下约 100 ms，出现读帧异常时应单列失败的耗时。若推屏居首，用同一张 640×480 的 RGB888 缓冲循环提交，比较驱动调用与完整绘制的差值。若这些开销已经超过 50 ms，先压这部分，再评估精修改动后的整轮余量。 [SDK 读帧超时](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/vision/port/maixcam/maix_camera_mmf.cpp#L1163)
3. **按改动面从小到大做板上 A/B。** 同一帧流将现行 ROI 精修与整图基线做对照。保留原阈值、工作分辨率和标定，比较检出帧、P95 角点/位姿差、最长漏检段和重捕获。若粗匹配在高纹理场景成为热点，再评估平方距离与空间分桶，分桶需保留现有连通分组的候选关系，包括可把两组连接起来的白片。随后再试 RGB/原生灰度、VPSS 小图或显示流水线，逐项记录收益。
4. **用实际帧率和延迟验收。** 在 MARK 持续可见、逐帧推屏的组，用稳态帧计数除以实际跨度，分别报相机交付、算法完成、实际提交到 VO 和 UART `0x0001` 的频率。以显示开启时每秒处理超过 20 张新帧为目标，同时报告显示提交频率、帧龄、间隔 P50/P95/P99、最长发送间隔和丢帧。控制协议要求至少 20 Hz 发速度，超过 100 ms 未收到会清零。首版每轮只发一次，约 3 Hz 已低于协议要求。后续若独立发送速度，仍需记录所用视觉结果的年龄。 [速度发送与超时协议](../../../../protocol/Serial-Communication-Protocol-v0.5.md#5-规则)

桌面实验的改动只在临时副本中执行。建议下一轮先在同一台 MaixCAM-Pro 上测原图精修和常驻开销，再按测得的占比安排改动。直接缩小工作图有检出代价，编译级别调整留到主要瓶颈确认后单独比较。
