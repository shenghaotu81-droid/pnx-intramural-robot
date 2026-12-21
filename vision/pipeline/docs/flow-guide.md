# MARK 主链流程导读

配置直接读取手填值。位姿输出 schema=6，跟踪输出 schema=2。几何和滤波推导见[API 与推导](api-derivations.md)。

```mermaid
flowchart TD
    A[离线解码 BGR 并计算帧戳]
    A --> G[调用方准备双灰度图]
    subgraph PL[Pipeline.process]
        B[工作图白片分割] --> C[邻接组内筛选四片成框]
        C --> W[工作灰度布局验真与候选择优]
        W --> D[屏幕排序与安装映射]
        D --> E[在灰度原图 ROI 求四个角点]
        E --> P[按物理顺序求 MARK 位姿]
        T[可选 Tag 检测与位姿]
        P --> I[按 MARK 再 TAG 排列观测]
        T --> I
        I --> K[跟踪器按来源筛选并更新或 coast]
    end
    G -->|工作灰度图| B
    G -->|灰度原图| E
    G -->|灰度原图| T
    subgraph OFF[离线输出]
        O[写观测与轨迹并汇总]
        V[可选渲染与 MJPG 编码]
    end
    I --> O
    K --> O
    I --> V
    K --> V
    E -. last_detection .-> O
    E -. last_detection .-> V
```

## 1. 启动与配置

从仓库根目录执行：

```bash
cmake -S vision/pipeline -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build --output-on-failure
build/marker_app --video vision/pipeline/docs/homework-setup/data/raw/marker_video.avi
```

依赖 C++17、OpenCV ≥4.6 和 AprilTag ≥3.3。始终构建检测、位姿和跟踪；`VISION_BUILD_TOOLS=OFF` 关闭应用/标定工具，`BUILD_TESTING=OFF` 关闭测试与验证工具。两者同时关闭时只构建算法库。

入口 `tools/apps/marker/main.cpp` 只接受 `--video VIDEO`，检查未知、缺值、重复参数和把选项误写为值的情况。配置目录固定为源树 `config/`；main 加载 offline.yaml 后调用 `run_offline`。runner 打开视频并检查 FPS 后构造一次 Pipeline，构造函数从该目录加载 detector.yaml、pose.yaml 和 tracking.yaml。

| 配置 | 内容与消费者 |
|---|---|
| detector.yaml | preprocess 原图白阈 200，geometry 工作图白阈 200 和候选凸包简化基准 epsilon=2，corner 配置固定安装排列和原图 ROI 外扩 48 px |
| offline.yaml | 工作图宽高 832×624，输出目录 `outputs/marker`、视频名 `overlay.avi` 和 `overlay: true`，也是 C++ 默认值 |
| pose.yaml | 相机标定路径；四点平面模型和 source_unit；Tag 白名单与实际边长 |
| calibration.yaml | K、畸变、1440×1080 分辨率与标定重投影误差 |
| tracking.yaml | source、profile 文件路径 |
| tracking_profile.yaml | 初估、待标定的 R、加速度 PSD q 和初速方差 |

`include/vision/config/` 存放配置类型和加载声明，包含应用组合类型 `app_config.hpp`。`src/config/` 的四个 loader 只读取值；`reader/value_reader.hpp` 共享节点到 C++ 值的转换。不检查手填字段的类型、范围、未知/重复键、schema 或排列。配置文件打不开仍报告 I/O 错误。

`pose.yaml` 的 `geometry.model_points: [[0,0],[80,0],[80,80],[0,80]]` 按 P0/P1/P2/P3 排列；`source_unit: "mm"` 把四点变为 `(0,0,0)`、`(.08,0,0)`、`(.08,.08,0)`、`(0,.08,0)` 米。PnP 不读取图案多边形；测试渲染图案由测试夹具保存。识别板宽 115 mm、高 120 mm，PnP 使用其中 80×80 mm 白色 MARK 的结构角。图纸见[MARK 尺寸示意图](homework-setup/assets/marker_dimensions.jpg)。

P0、P2、P3 分别取模型左上、右下、左下 L 片的外侧边交点。P1 取模型右上短 M 片外侧上边与外侧右边的交点。S 片可连接邻接组，检测目标是这四处结构角。每帧检测使用当前工作图的布局和原图轮廓支持。

固定排列 `physical_to_screen[p]` 表示物理 Pp 对应屏幕哪个槽：0=左上、1=右上、2=右下、3=左下，当前为 `[0,1,2,3]`。内部直接查表，不逐帧重猜身份。

安装核验：拍清晰图，对照实物/图纸标 P0…P3，检查叠加屏幕槽位与配置一致；让轨道走一遍并覆盖预期晃动，确认上下两带和带内次序不交换。换装/换相机后重做。固定映射不支持跨 90° 翻转或使上下带交换的严重透视。

`run_offline` 打开视频，保留 `INPUT_OPEN_FAILED` 与 `INPUT_FPS_INVALID`：FPS 必须有限且为正，才能生成时间戳及跟踪 dt。录像名义时间为 `llround(frame_id × 1e6 / fps)`，写入 `CaptureStamp.received_us_`。runner 将 BGR 原图转灰度，同时先缩放 BGR 再转出工作灰度图，把两图和帧戳交给 `Pipeline::process`。Pipeline 用输入帧戳串联检测、MARK 位姿、可选 Tag 位姿与跟踪，缺检帧继续推进跟踪。runner 用同一输入帧戳写观测文件，从返回值写位姿、完整跟踪结果并汇总。它在下一帧前读取 `last_detection()` 的检测状态和角点，叠加投影使用 `pose_config()`。

离线入口沿用管线默认开关。板端入口可在处理帧前分别设置 MARK 和 TAG 检测。跳过 MARK 检测时仍发布当前帧号、时间戳及一条空 MARK 位姿观测。跳过 TAG 检测时清空角点缓存，省略 APRILTAG 观测。跟踪器仍收到本帧时戳，并按配置来源更新或预测。 [按帧库接口](../README.md#按帧调用库接口)

## 2. Detection：从当前帧得到真实四角

`src/detection/` 按步骤保留一级子目录：`preprocess/` → `geometry/` → `corners/` → `pipeline/`，各子目录内直接放实现与声明，不再嵌套。目录层级与 pose/tracking 一致，命名空间为 `mark::detector`。

| 文件 | 责任 |
|---|---|
| pipeline/detector.cpp | 公开入口、图像格式与帧序检查、结果帧号、持有检测缓冲 |
| preprocess/preprocess.cpp/hpp | 工作图、原图只读视图、像素中心映射 |
| geometry/geometry_observation.cpp/hpp | 工作图白片轮廓、边框和截断事实 |
| geometry/match_quad.cpp/hpp | 白片归组、筛选四片成框、验证布局并为每组择一 |
| corners/screen_order.cpp | 屏幕 LT/RT/RB/LB 排序 |
| corners/corner_observation.cpp/hpp | 按候选在原图 ROI 内建立轮廓索引、粗角查真实角片 |
| corners/corner_edge_fit.cpp/hpp | 连续支持提取、两条 L2 直线与交点 |
| pipeline/decode_stage.cpp/hpp | 安装映射、逐角解析、float 发布和检测编排 |

类型在 `include/vision/types/`：`detector_types.hpp` 存帧输入、检测与 `FrameResult`；`corner_types.hpp` 存共享四角类型和排序声明；`prepared_frame_types.hpp` 存工作图、坐标映射与 `WhiteComponent`。解码和公开入口共用 `FrameResult`，没有重复结果容器。上述算法类型的成员使用下划线后缀，普通函数使用 snake_case。

**输入边界。** `Detector::process` 检查两张非空 2D CV_8UC1 灰度图、非负时间及递增帧号/不倒退时间，防止非法图像进入 OpenCV。相同时间戳可检测，跟踪另要求不同时间才能测速度。两图只读。preprocess 不重复检查格式或手填配置。

**分割、归组和成框。** `preprocess` 记录两张输入图的实际宽高比例，使用像素中心映射引导原图搜索。`extract_white_components` 按工作白阈提取白片，二值输出由 `Detector` 按工作图尺寸复用。`match_quads` 按原下标顺序归组，用轴向间距先排除超出跨度的组件对，再比较欧氏距离。S 片可作空间桥。在组内，按凹口朝向和共边白臂的轴向间隔搜索未贴边的四片组合。宽高各达到该组合对应边长 1/20 的四片参与凸包。按原探针顺序 `{1,0.5,0.75,1.25,1.5,2}` 取第一个四点结果，四块须各提供一个角。 [局部候选推导](api-derivations.md#像素轮廓和角点)

**布局验真与择优。** 按屏幕顺序建立候选到 81×81 方片的透视关系，只采样白臂、暗区和短 M 凹口等区域。每对白、暗区的均值差须大于两区方差和的平方根。任一排列满足三长 L 一短 M 即通过。同组有多个通过者时，复用 `Detector` 持有的小方片缓冲完整归一，用一张积分图求四种旋转布局的亮区和全图灰度和。按原亮暗区均值差选最大者，同分保留先到候选。每组至多一个粗框，其顶点按像素中心映射回原图。物理角顺序由安装映射决定。 [取样位置与判据](../../docs/performance/field/maixcam-pro-field-data-analysis.md#第一步先找四边形再按归一后的-mark-布局验真)

**排序和角片。** `order_screen_corners` 按 y 分上下带、按 x 分带内左右，检查有限、非零叉积和严格凸。`decode_stage` 查固定排列得到物理角顺序，相邻粗角给出两条指导边。`OriginalContourIndex` 对候选粗四角的外接框外扩 `corner.roi_margin_px`，裁到原图范围，再做阈值和外轮廓提取。候选在 `Detector` 持有的原图尺寸缓冲上借用当前 ROI 大小的连续视图。四角共用该 ROI 的轮廓，拒绝触及 ROI 边缘的角片和四角间的轮廓复用。

**短 M 的归属。** 先拟合三个长 L，复用 P0、P2 朝向 P1 的两条外边。P1 原角片任一边超现有容差，或缺少完整轮廓时，再查两条外边交点处的角片。新角片须完整、未占用，且两边都符合容差。仍用同一 ROI。 [第二步实施](../../docs/performance/implementation/pipeline-mark-short-corner.md)

**每角一次拟合。** `fit_observed_corner` 以所选位置最近的轮廓点为锚，两方向各走不足半圈。bbox 尺度的四分之一探针区分两条边，前后各 3 个轮廓索引的切向窗口按指导方向分组，只用首段连续支持。沿弧跳过初始 5 像素（2 像素转折修剪，避开圆角像素，另加 3 像素切向半窗），尾端修剪 2 像素。每组至少两点且首尾不重合，各调用一次 `cv::fitLine(DIST_L2)` 并求两线交点。保留原角片且遇到 `NO_LINE_SUPPORT` 时沿用粗位置，其它拟合失败丢弃候选。P1 交点超出角片像素范围及容差时，仅在沿用原角片且粗角仍有同片轮廓支持的情况下保留粗角。

**发布。** `publish_float_detection` 将四角转为 float 后检查有限、图内和凸环，再输出屏幕四角及固定 P→屏幕排列。位姿/跟踪预测不反馈成检测。

## 3. Pose：可选名义估计与多解分歧

`src/pose/` 保持 io、validation、estimation、tag 四个步骤目录。`PoseConfig` 保存相机、四点模型和 Tag 配置；构造求解器克隆 K/dist，防止调用方改 Mat 影响后续求解。配置不另作合法性验证。

`estimate_mark` 由调用方提供当前帧检测、有效索引和已确定的角点排列。无检测时返回空估计。平面求解检查标定图像尺寸及像素凸环，校验失败时报告 `IMAGE_SIZE_OR_QUAD_INVALID`。模型由配置生成共面点，求解前检查平面内坐标有限。发布时的屏幕排序可能改变凸环顺序，因此位姿按安装映射取点后仍复核像素四边形。

`solvePnPGeneric(SOLVEPNP_IPPE)` 产生平面候选，`evaluate_pose` 独立重投影并排除非有限、非正深度或不可投影坏解。异常/退化可使合法候选减少；没有 RMSE 资格门，也不因两解接近丢掉整帧。

`PoseObservation.estimate_` 有值时包含最低 RMSE 合法支的 `pose_`、二维欧氏重投影 `rmse_px_`、位置分歧 `translation_spread_m2_`。对名义支 t0/e0 与其他支 tj/ej：

`wj=e0²/(e0²+ej²)`，两误差都为零时取 1/2；先按最大误差归一化防平方溢出。`S=Σwj(tj−t0)(tj−t0)^T`。

一个合法解时 S=0，两支平移相同时也可为零；它不是唯一性证明、完整 SE3 协方差或标定后验概率。候选和选支只在求解器内部。状态由 estimate 是否有值生成 `ESTIMATED / UNAVAILABLE`，故障可附 reason。

退出 Tag 直接使用灰度原图，通过 AprilTag 后端在 `quad_decimate=8` 的降采样图上提取四边形，再用原图精修边缘和解码。管线检查白名单、重复身份、图像、轮廓和 C 句柄。没有实际边长时仍可返回像素角，米制估计为空。`Pipeline::last_tag_detection()` 保留本帧检测，`APRILTAG` 位姿观测的 `detection_index_` 指向对应的原图角点。板端视觉 App 据此画框，并按 FOLLOW 规则选择目标。控制权和兑换完成由应用状态决定。 [应用配置](../../app/README.md#板端部署配置)

## 4. Tracking：R＋位置分歧与 CV 滤波

`src/tracking/` 保持 filter、measurement、lifecycle、io 步骤目录。正定检查放在 `filter/covariance_validation.*`，与卡尔曼运行期检查同属跟踪模块。

输入 `TrackingFrame{stamp_, observations_}` 只含位姿结果，不访问图像和求解器候选。同帧观测由调用方归组。适配器按配置的 source 筛选，检查检测下标不重复、名义平移有限且正深度、实际消费的 S 有限；噪声为 `R_eff=R_profile+S`。没有 RMSE 质量准入门。

跟踪以 `received_us_` 作为采样时刻。负时刻、重复或倒序输入会被拒绝。数学异常保留上一次状态。

CV 使用连续白加速度模型，按实际 dt 积分位置/速度/过程噪声，通过 Joseph 更新保持协方差。R/P 正定、量测有限、除法时间间隔和计算溢出检查保留。第一位置没有测得速度；第二个不同时刻初始化速度。多位置候选按 NIS 排序，精确平局或无轨迹时无法确定多目标身份就不硬选；不设 NIS 截断门。

有位置更新为 `MEASURED`；无更新为 `COASTING`，继续输出有限位置/速度/P，没有方差或超时清空有限结果的资格门。下游控制只消费轨迹、最近实测时刻和 P。coast 是预测；相机系速度包含自车运动。

换轮时由调用方显式调 [`Pipeline::reset()`](../README.md#换轮复位)。内部的 `TargetTracker::reset()` 清掉滤波状态、初速估计用的首个量测和帧序记录，下一轮从未建轨开始。切换检测开关仍沿用原轨迹。

默认 profile 为 `tracking_profile.yaml`：R=diag(2e-8,2e-8,2.5e-7) m²，q=0.5 m²/s³，初速方差=0.25 m²/s²。**初估、待标定**，纵深值还依赖尺度误差假设，推导和限制见[调参与标定](tuning-calibration.md)。`profile: ""` 仍可明确关闭数值跟踪。作业视频没有真实位置/速度 ground truth，不能从本算法输出循环标定 R/Q。

## 5. 输出

| 文件 | 内容 |
|---|---|
| observations.yaml | 每帧名义位姿/空估计、RMSE 和位置分歧，schema=6 |
| tracks.yaml | 每帧相机系位置、可选速度、P、最近实测时刻和轨迹状态，schema=2。单轨输出省略 ID。 |
| summary.yaml | 帧数、检测数、位姿/跟踪/原因计数和总耗时 |
| offline.video_filename | overlay=true 时的 MJPG/AVI 叠加视频，默认 overlay.avi |

已有输出目录可复用；同名文件覆盖，保留多次视频可修改 `.avi` 文件名。overlay=false 时调用方跳过 exporter 的 open/write/finish 和渲染，前三种数据文件照常写。视频临时文件是 `<stem>.partial.avi`，关闭编码器后改名；生产不逐帧读回，验收独立解码。

64 位帧号、微秒时刻与计数用十进制字符串写 YAML，避免 OpenCV 4.6 的 int 接口窄化或 double 丢精度。流头分别为 `PoseObservations` 和 `TrackingResult`。位姿流和跟踪流中的时间戳仅写 `frame_id` 和 `received_us`。

`run_report.*` 和 `run_console.*` 属于 app/reporting，叠加绘制在 app/rendering；它们只消费结果，不影响算法。验证工具和夹具在 tests，不进入生产库。`detection_replay` 和 `ippe_solution_count` 用法为 `工具 DETECTOR.yaml VIDEO OUTPUT [OFFLINE.yaml]`。省略最后一项使用 832×624，指定时使用该 YAML 的工作图宽高。
