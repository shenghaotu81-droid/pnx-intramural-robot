# MARK 视觉链：构建与运行

白片邻接组内按凹口和白臂几何筛选四片成框 → 透视归一验证三 L＋短 M，同组通过者择一 → 屏幕排序与固定安装映射 → 原图 ROI 内拟合长 L，用相邻长臂约束短 M 的归属和交点 → 平面 IPPE 名义位姿 → 相机系 CV 跟踪。运行细节见[流程导读](docs/flow-guide.md)。

## 构建

从仓库根目录执行，依赖 C++17、CMake ≥3.16、OpenCV ≥4.6、AprilTag ≥3.3。

```bash
sudo apt-get install --no-install-recommends build-essential cmake libopencv-dev libapriltag-dev
cmake -S vision/pipeline -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build --output-on-failure
```

按帧库 target `vision_pipeline` 始终构建。`VISION_BUILD_TOOLS=OFF` 关闭应用和标定工具，`BUILD_TESTING=OFF` 关闭测试；两者同时关闭只构建算法库。关掉的是三块：`tools/apps`（marker_app）、`tools/calibration`（标定工具）、`src/app`（vision_app：offline_runner 等）；其中 `src/app` 需两个开关都关才跳过。各模块公开接口在 `include/vision/`。

## 运行

```bash
build/marker_app --video vision/pipeline/docs/homework-setup/data/raw/marker_video.avi
```

命令行只接受 `--video VIDEO`。`marker_app` 从源树 `config/` 读取 `offline.yaml` 的工作图尺寸、输出目录、AVI 文件名和 overlay 开关。`run_offline` 把同一目录传给 Pipeline 构造函数，由它加载 `detector.yaml`、`pose.yaml`（含标定引用、四点模型和 Tag 配置）和 `tracking.yaml`（含 profile 引用）。

要复跑 1088 / 835 的板用检测基线，离线工作图用 832×624，检测参数用 [推荐配置](../docs/suggestion/detector.suggested.yaml)，并为每段录像配对标定。[逐帧验证报告](../docs/performance/implementation/pipeline-grayscale-roi.md)

默认输出 `outputs/marker/{observations.yaml,tracks.yaml,summary.yaml,overlay.avi}`。已有目录可复用，同名文件覆盖；更改 `video_filename` 可保留不同叠加视频，文件名使用 `.avi`。`overlay: false` 关闭视频编码与渲染，位姿/跟踪/汇总仍写出。视频固定 MJPG，关闭编码器后从临时 AVI 发布。

配置文件中出现的字段覆盖结构体默认值，省略的字段保留默认值。主配置或所引用的文件打不开时抛出异常。加载器直接读取手填值，不检查字段类型、范围或 schema。终端输入、视频读取、跨模块输入和运行期数值安全检查保留。资源路径相对配置目录解析，输出目录相对运行工作目录解析。[加载器验证报告](docs/config-loader-report.md)

## 按帧调用（库接口）

调用方链接 `vision_pipeline`，包含 `<vision/pipeline.hpp>`。每条帧流构造一次 Pipeline，再按帧号顺序串行调用。下面的 `capture` 是已打开的视频，`fps` 是已校验的正帧率，`work_size` 由离线配置 `work_width` 和 `work_height` 给出，推荐 832×624。

```cpp
mark::Pipeline pipeline(config_dir);
cv::Mat image, work_bgr, work_gray, original_gray;
for (uint64_t id = 0; capture.read(image); ++id)
{
    const auto us = std::llround(static_cast<long double>(id) * 1e6L / fps);
    cv::resize(image, work_bgr, work_size);
    cv::cvtColor(work_bgr, work_gray, cv::COLOR_BGR2GRAY);
    cv::cvtColor(image, original_gray, cv::COLOR_BGR2GRAY);
    const auto out = pipeline.process(work_gray, original_gray, {id, us});
    // out.tracking 含轨迹、事件、NIS 和输入帧戳。out.poses 含 MARK 和 APRILTAG 观测。
}
```

两张输入均为同帧、同视野的 CV_8UC1 灰度 Mat。工作图用于粗检，原图尺寸保留用于精修、标定和可选 AprilTag，帧戳的时间单位为微秒。离线调用方保留解码的 BGR 原帧作叠加和导出，并按上例准备灰度图。板上视觉 App 直接使用相机 VPSS 两个 NV21 输出的 Y 平面，使用捕获时刻调用同一接口。每帧先返回 MARK 观测（缺检也有一条空观测），再追加检测到的 APRILTAG。跟踪器按配置筛选观测来源，当前 `tracking.yaml` 选择 MARK。

`set_mark_detection()` 和 `set_tag_detection()` 分别控制对应检测，从下一次 `process()` 起生效。两路开关默认开启，TAG 还要求 `pose.yaml` 中的 `tag.allowed_ids` 非空。关闭 MARK 后，检测缓存为带本帧帧号和时间戳的 `NOT_DETECTED`，并发布一条空 MARK 位姿观测。关闭 TAG 后，角点缓存为空，本帧无 APRILTAG 位姿观测。跟踪仍逐帧推进，缺测时已建轨继续预测，不按时间自动清轨。量测是否过期由调用方判断。

`process()` 正常返回后，离线渲染和汇总可从 `last_detection()` 读取本帧 MARK 检测。板端 App 可从 `last_tag_detection()` 读取本帧 AprilTag 检测，含 ID、帧戳与原图角点。由实际检测生成的位姿观测，其 `detection_index_` 是该检测在同源列表中的下标。TAG 未配置尺寸时仍可有检测和角点，位姿估计为空。未启用 TAG 或本帧未检出时，TAG 列表为空。

两个检测接口都借用本帧缓存，下次 `process()` 或 `reset()` 会覆盖内容，跨帧保存请复制。`pose_config()` 借用构造时加载的只读配置，复制其中的 `cv::Mat` 头仍共享矩阵数据，请保持只读。引用随 Pipeline 销毁而失效，读取、处理帧和复位应串行。

### 换轮复位

同一进程开始新一轮兑换时，在首帧 `process()` 前调用 `pipeline.reset()`。它清空检测和跟踪的帧序记录、G4 轨迹、MARK 和 TAG 检测结果，保留配置、检测器和两路开关。帧号和时戳可沿用相机的连续值，也可重新起算，轮内仍须严格递增。

复位后缺测帧没有轨迹。首次唯一有效量测重新建轨，第二次成功关联才给速度。正常丢帧、切换检测开关都不会触发复位。[复位与回归报告](docs/pipeline-reset-report.md)

## 使用边界

R=diag(2e-8,2e-8,2.5e-7) m²、q=0.5 m²/s³、初速方差=0.25 m²/s² 是**初估、待标定**，依据见[调参与标定](docs/tuning-calibration.md)。空 profile 可关闭数值跟踪。录像没有真实位置/速度 ground truth，不能证明板端精度；coast 是预测，相机系速度包含自车运动。

固定安装映射需赛前按实物核验，不支持跨 90° 翻转或上下带交换。核验步骤、输出字段、标定工具及图纸见[文档索引](docs/INDEX.md)。
