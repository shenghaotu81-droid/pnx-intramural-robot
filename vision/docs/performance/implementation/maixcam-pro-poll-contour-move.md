# MaixCAM-Pro 第一步空读与轮廓转存优化

第一步已完成。`Serial::poll()` 避开 SDK 空读等待，工作图轮廓直接移入白片组件。两项都用现有部署配置和 SDK。第二步已确认可用原版 OpenCV 4.10.0 在 C906 上只给轮廓扫描文件启用 RVV 0.7.1，仓外交叉构建已通过，并已接入部署工程。下文保留构建方案与原验收计划，实测结果和切换依据见第二步实施报告。 [第五轮板测](../board/round-5/maixcam-pro-board-profile-round5.md) · [第二步实施报告](maixcam-pro-opencv-rvv-deployment.md)

## 第一阶段改动与验证

- **串口。** 先交付队列，再用 `available(0)` 查询待收字节。正数时以已到达字节数读取，最多 256 字节。零字节继续处理 Parser 的缓存，负值沿用读错误处理。拆包、连包、ACK、去重和重发仍走原逻辑。SDK 在有数据但实际短读时仍可能等待。 [串口入口](https://github.com/shenghaotu81-droid/pnx-intramural-robot/blob/50a8b81/vision/serial/src/serial.cpp#L142) · [SDK 读取实现](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/peripheral/port/linux_common/maix_uart.cpp#L450-L584)
- **轮廓。** 按外轮廓数预留组件容量，先算框和接边状态，再把点数组移动入表。原先从轮廓到组件和组件入表各拷贝一次；两处深拷贝都去掉。继续使用 `RETR_EXTERNAL + CHAIN_APPROX_SIMPLE`。 [工作图轮廓](../../../pipeline/src/detection/geometry/geometry_observation.cpp)
- **主机回放。** 改前 `0ed5d5f` 与改后同机回放，16 份输入共 **11479 帧**，分别比较检出、角点、位姿和跟踪的逐帧 CSV，全部逐字节一致。作业 **1088/1676**、C3 **835/1356**。覆盖八段实地、两种屏摄缩放、Profile4 的实地与文字双 Y、Profile5 的两轮双 Y。132 个合成对照样本的粗框及精修输出也逐字节一致。视觉测试 **13/13**、串口测试 **4/4**。 [回放与校验值](data/maixcam-pro-poll-contour-replay.csv)
- **串口伪终端。** 主机运行实际 MaixCDK Linux UART 后端，替代硬件引脚复用。改前 40 次空轮询触发 40 次短睡眠，P50 **2.96 ms**，改后触发 **0** 次。拆包、连包、跨 256 字节边界、同序号去重、ACK 和重发的交付结果一致。MaixCAM 部署入口已用固定 SDK 交叉构建，临时目录中的打包前置产物已生成。 [串口行为说明](../../../serial/README.md#行为)

Profile5 的 232 稳态窗里，空 UART 读均值约 **3.2–3.3 ms**，工作轮廓转存总耗时约 **0.55–1.56 ms**。这些是改前开销，实机收益和实物 UART 联调待验证。只扣空读和快照，暂停显示的循环 P95 仍约 **48.13 ms**，工作图扫描继续是下一项。部署第一步按现有应用更新流程打包，沿用板上的 232 和现有 SDK。 [逐帧预算](../board/round-5/profile5-retest-budget.csv) · [版本更新](../../maixcam-app-update.md)

## 第二步构建与原验收方案

### 构建唯一候选

采用 **OpenCV 4.10.0 + 玄铁 musl 2.8.1**。官方 4.10 的 `C906FDV` 工具链预设因 64 位向量元素支持受限，实际选用标量 `c906fd`。应用在 4.10 使用的公开 `cv::findContours` 已进入 `contours_new.cpp`，两种现用模式的行扫描共用 `ContourScanner_::findNextX`。用仓外 CMake 编译属性只给这一个原版源文件启用 RVV 0.7.1，库的其它文件按 `-mcpu=c906fd -mabi=lp64d` 构建。实测 SDK 自带的 2.6.1 编这份源码报向量内建参数错误，2.8.1 编译通过。用下面的构建设置已经链接出 musl RISC‑V 的 `core` 和 `imgproc`，扫描目标文件中有 8 位向量加载、比较，未生成 64 位向量元素设置。此处做的是交叉验证，尚未在板上测得收益。 [4.10 工具链预设](https://github.com/opencv/opencv/blob/4.10.0/platforms/linux/riscv64-071-gcc.toolchain.cmake) · [4.10 轮廓入口](https://raw.githubusercontent.com/opencv/opencv/4.10.0/modules/imgproc/src/contours_new.cpp) · [4.10.0 源码](https://github.com/opencv/opencv/releases/tag/4.10.0) · [玄铁 musl 2.8.1](https://occ-oss-prod.oss-cn-hangzhou.aliyuncs.com/resource//1705396382457/Xuantie-900-gcc-linux-5.10.4-musl64-x86_64-V2.8.1-20240115.tar.gz)

在临时工具链文件指定 `riscv64-unknown-linux-musl-gcc/g++` 2.8.1、`CMAKE_SYSTEM_NAME=Linux`、`CMAKE_SYSTEM_PROCESSOR=riscv64` 和上述标量默认参数。用 CMake 3.19+ 将下段保存为仓外 `contour-rvv.cmake`，通过 `-DCMAKE_PROJECT_OpenCV_INCLUDE=<绝对路径>` 加载。配置 `Release`、`BUILD_SHARED_LIBS=ON`、`ENABLE_PRECOMPILED_HEADERS=OFF`、`WITH_OPENCL=OFF`。构建生产闭包时用 `BUILD_LIST=core,imgproc,imgcodecs,highgui,video,calib3d`，由 OpenCV 一同构建 `features2d` 和 `flann`。 [OpenCV 构建参数](https://docs.opencv.org/4.x/db/d05/tutorial_config_reference.html)

```cmake
function(enable_contour_rvv)
    set_property(SOURCE "${CMAKE_SOURCE_DIR}/modules/imgproc/src/contours_new.cpp"
        TARGET_DIRECTORY opencv_imgproc APPEND PROPERTY COMPILE_OPTIONS
        -mcpu=c906fdv -march=rv64imafdcv0p7xthead -mabi=lp64d
        -mrvv-vector-bits=128 -D__riscv_vector_071 -fno-tree-vectorize)
endfunction()
cmake_language(DEFER CALL enable_contour_rvv)
```

### 打包与验收

1. **先做独立测包。** 临时 MaixCDK 工程用独立 App ID，两份回放程序分进程加载原 4.9 和候选 4.10。候选同时替换 SDK OpenCV 组件的头文件和库，以及部署工程另链的 `calib3d/features2d/flann`，将需要的 `.so.410` 文件随包放进 `dl_lib/`。用现有的 `$ORIGIN/dl_lib` 路径加载该套库，保留系统的 4.9 给原程序。构建时核对候选依赖闭包全为 4.10，将库版本、加载路径和帧号写入结果。两轮已有的 24 对双 Y 随临时测试输入准备，只在本机和板端使用。
2. **一次运行自动得出结果。** 主机先复跑旧素材；板端同一批 Y 图自动执行改前和改后比较，包含工作图外轮廓和原图实际 ROI 的点列及顺序、角点、位姿、跟踪。记录首个差异、两级轮廓耗时和是否达标，生成一份结果文件。板上操作只需安装、点开一次并回传文件，无需切阈值、换画面或手动比对。已有原图的离线性能只计扫描和检测，不将它换算为实时新帧率。
3. **按结果决定是否换库。** 逐点和逐帧输出一致、完整应用可加载运行、常态工作图轮廓明显缩短，才接入正式部署工程。工作图均值约 **8 ms** 是第五轮推得的预算目标。若出现输出差异、运行指令不兼容或收益不足，保留第一步的 OpenCV 4.9，继续按既有方案处理粗匹配长尾。若候选通过，再用正式 App 在同一个固定 MARK 上跑一次，核对开显示的新帧率和循环 P95，目标为 **至少 25 Hz / 不超过 40 ms**。 [预算与正式验收](../board/round-5/maixcam-pro-board-profile-round5.md#常态阶段与-40-ms-缺口)
