# vision

校内赛机器人视觉侧代码（跑在 MaixCAM 上）。

## 结构

- 板端照片、静态内参与动态 q 标定素材的采集和导出见[采集工具](tools/README.md)。
- 历轮板测、实现对照和实地 FOLLOW 数据见[性能报告与数据索引](docs/performance/README.md)。
- `pipeline/`：视觉管线库，密封。检测 → 位姿 → 跟踪。新一轮开始前可调用 [`Pipeline::reset()`](pipeline/README.md#换轮复位) 清除上一轮的跟踪状态和检测结果。
- `controller/`：通用控制器库。根据当前状态和期望状态算速度，可读取平滑 yaw 和最后采用的量测时刻。航向滤波与速度计算可分步调用，航向环可直接用定位角 θ。[控制器接口](controller/README.md#航向滤波与速度计算)
- `localization/`：定位状态库。用量测锚定相对参照的朝向角和有符号垂直距离，量测间按车体系速度推算。[定位接口](localization/README.md#接口)
- `adapter/`：适配层库。把 pipeline 的相机系输出转成车体系，按 mode 拼出 G5 要的 CurrentState/DesiredState，只做几何 + 语义，不做判断。
- `camera/`：相机库。MaixCDK 相机 → 管线帧，无缓冲读。
- `gyro/` 读取板载陀螺仪并在启动时校准零偏，为正式程序提供车体系角速度。 [接口与配置](gyro/README.md)
- `display/`：显示库。纯渲染器，把算好的东西画出来再上屏。
- `serial/`：串口库。MaixCAM 与控制板之间的串口通信（协议 v0.5）。同一实例的收发、轮询和重发可跨线程调用。[串口调用约定](serial/README.md#行为)
- `app/`：应用层。[正式主程序](app/README.md#正式主程序)选动作和目标，[动作库](app/README.md#动作库)通过 adapter、controller 和 localization 计算速度，速度发送线程定拍发送。部署工程打包正式程序，[跟随工具](app/tools/app-test/README.md#构建)独立打包，供单独调参与导出曲线。[测试与打包报告](app/docs/main-test-report.md) · [后续工作](docs/maixcam-app-next-steps.md)

## G1–G5 是什么

G1–G5 是管线里五个环节的代号：

- **G1 检测**：从图像里找出 MARK 和 TAG 的四个角点。MARK 走二值化、轮廓、多边形近似、角点拟合、排序和几何验证，TAG 由 AprilTag 后端检测并解码。
- **G2 位姿**：用 PnP（IPPE）从角点算目标在相机系下的位姿。IPPE 给出两个解，取 RMSE 最小的当名义值，另一个解与名义值的差距记成 S，加进不确定度。输出的 `rvec` 来自名义解。
- **G3 状态机**：`app/` 中的[动作库](app/README.md#动作库)按指定目标执行跟随、转动搜索、平移搜索、对准和调距，维护定位状态并调用 G5。[主程序](app/docs/main-design.md#分工)负责选择和组合动作、投放和退出。电控处理结束 RFID 和 1 分钟时限，视觉等电控切出 Auto。[实施报告](app/docs/actions-implementation-report.md) · [测试报告](app/docs/actions-test-report.md)
- **G4 跟踪**：卡尔曼滤波，在 `pipeline/` 里。对 G2 的位置做滤波，给出滤波后的位置、表观速度和协方差 P；检测丢帧时靠预测续着。只管位置和速度，不管朝向。
- **G5 通用控制器**：在 `controller/` 里。输入当前状态 + 期望状态（同一 2D 系），输出期望速度 (vx, vy) + 角速度 ω。内部做 P 控制 + 前馈 + 旋转补偿（ω × p）+ 朝向平滑；不做坐标变换，不解释输入是什么意思。

## pipeline 对外输出

- 朝向由 G2 名义解的 `rvec` 给出。adapter 用安装外参把板面法线转到车体系，计算正对为 0、俯视逆时针为正的 yaw。[变换公式](adapter/README.md#做法)
- G4 轨迹给出滤波后的位置、速度与 P，板端配置使用 MARK 量测。板端视觉 App 跟 TAG 时直接使用 G2 的米制位置。 [管线接口](pipeline/README.md#按帧调用库接口)

## 构建

`vision/CMakeLists.txt` 已接入 pipeline、controller、adapter、localization 及板端相关模块。运行主机测试时，按各模块说明独立构建并执行 CTest。例如 pipeline 使用 `cmake -S vision/pipeline -B build/pipeline-test && cmake --build build/pipeline-test && ctest --test-dir build/pipeline-test --output-on-failure`。

当前结果可视化呈现（来自 pipeline）：[outputs](pipeline/docs/homework-setup/outputs/marker/overlay.avi)
