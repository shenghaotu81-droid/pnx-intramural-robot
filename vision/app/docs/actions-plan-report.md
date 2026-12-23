# 动作库方案核对报告

[动作库方案](../README.md#动作库)可行。主程序选动作和目标，动作库维护一份定位状态，每帧返回一条速度指令。现有 adapter 和 localization 的接口够用。本文记录方案与第一步骨架核对。第二步已接入控制器分步调用，第三步已完成动作库专项测试。[实施报告](actions-implementation-report.md) · [测试报告](actions-test-report.md)

## 第一步骨架

- [状态机](../include/state_machine.hpp)、[动作类型](../include/actions_types.hpp)、[动作配置](../include/actions_config.hpp)和[加载器](../include/actions_config_loader.hpp)放在 `include/`。[五个动作的内部接口](../src/actions.hpp)放在 `src/`。`state_machine.cpp` 和 `actions.cpp` 各留一行注释占位。
- [动作配置加载器](../src/actions_config_loader.cpp)沿用 adapter 和 controller 的写法，用 OpenCV 读取 YAML。只覆盖文件中给出的参数，缺项保留默认值。文件打不开时抛 `std::runtime_error`，错误信息带文件路径。
- [app 构建目标](../CMakeLists.txt)纳入三个源文件，独立构建和视觉顶层构建共用 adapter、controller 和 localization。部署工程补齐 localization 的源码和头文件路径，随包保留 [actions.yaml](../config/actions.yaml)。现有跟随测试仍直接调用控制器。
- README 补全 `app` 命名空间，`tick`、`freshness`、位置和速度查询统一传 `adapter::Target`。补了可选量测时戳、去重、首帧与长间隔处理、复位范围和四项待实车调的默认值。
- 分清两个搜索动作在锚定前后的行为。backup 用纵向位置 P 环双向调距，同时用航向 P 环保角。动作支持 MARK 和 TAG，当前退出流程只对 TAG 使用。

## 动作与定位

- `update` 分别缓存两路观测，`tick` 只用所选目标。检出时刻与滤波器采用 yaw 的时刻分开记。被拒收的 yaw 也要去重，否则重复输入同一帧就可能触发三帧重捕。仅同帧位置和已采纳 yaw 齐全时校正 θ 和 d，其余帧积分。[航向滤波](../../controller/src/yaw_filter.cpp)
- MARK 和 TAG 共用 θ 的前提是法线同向。两条参照线可以有不同的 d。[定位状态](../../localization/include/localization/localizer.hpp)只有 θ 和 d。主程序按 `freshness(target)` 判断量测时效，不增加距离查询接口。检出时 yaw 仍可能被拒收，因此换目标后首次校正前 backup 继续给零速，避免用旧距离。
- 主循环 10 Hz 时一帧约 0.1 s。积分步长上限取 0.2 s，容纳一次漏帧。更长的停顿只推算 0.2 s，新鲜度仍按实际时间差计算。
- 未锚定时 follow 有位置就只平移，align 停车，search_rotate 单向转，search_lateral 只平移。平移中首次锚定就保持当时的 θ。左转时 θ 减小，所以左界为 −1.05 rad，右界为 1.05 rad。[定位积分](../../localization/README.md#做法)
- `set_search_lateral_velocity(double velocity)` 只更新本实例的平移搜索速度，初值取 `ActionsConfig::search_lateral_velocity`，不增加配置项。以向右搜 3 s、再向左搜 5 s 为例，主程序先设 −0.1 m/s，满 3 s 后在 `tick()` 前改为 +0.1 m/s，再过 5 s 结束搜索。期间持续执行 search_lateral，换向不重取保持角。计时和停止由主程序负责。

## backup 调距与保角

[退出流程](../../adapter/README.md#mode--target)先 align 再 backup。backup 令 `vy = 0`，此时 `ḋ = -vx·cosθ`。正对时 d 偏大就前进，偏小就后退。航向漂移会使车身偏离原来的退车路线，调距期间仍需纠偏。偏角达 90° 时纵向运动无法调距，超过 90° 时距离误差会增大。

search_lateral 保持进入动作或首次锚定时的 θ。backup 则跟踪 [adapter 的 `backup_target_heading`](../../adapter/include/adapter/config.hpp)，默认与 `align_target_heading` 同为 0 rad。航向误差进入 `heading_deadband` 时只将角速度置零，纵向继续按距离误差调节，不加前馈。没有当前目标的有效 d 时整条指令置零。沿用现有配置，无需新增参数。

## θ 进航向环

1. MARK 和 TAG 共用一个航向滤波器。切换时先调 `update_yaw(std::nullopt)`，只清重捕窗口。保留平滑值和最后采用时刻，两个目标的样本不混在一起计数。
2. 有新 yaw 时调用 `update_yaw(raw_yaw, stamp_us)`，结合 `last_accepted_yaw_us()` 判断本次量测是否被采纳。缺测传空。按同帧位置和航向采纳结果校正或积分。
3. 用 `compute(current, desired, θ)` 算速度。积分得到的 θ 直接进航向 P 环，不参与量测滤波。板端视觉 App 仍调原 `update()`。[控制器拆分与回归报告](../../controller/docs/controller-split-report.md)

## 换轮

主程序在新一轮首帧前分别复位管线和动作库。[`Pipeline::reset()`](../../pipeline/docs/pipeline-reset-report.md) 清空旧轨迹和检测结果，首个 MARK 量测重新建轨，速度留空。`StateMachine::reset()` 负责定位和航向滤波等动作状态。两者由主程序分别调用，动作库不增加管线依赖。

相机和串口可以持续工作。主程序清除上轮目标缓存、计时和事件标志，继续处理串口消息。上一个动作收到确认或失败后再发送下一个动作。[串口调用约定](../../serial/README.md#行为)

## 后续同步

- 主程序组装 `Input` 时，MARK 要核对 G4 最近一次位置量测与 G2 姿态是否同帧。G4 的 COAST 预测和 TAG 缓存位置都不能当新量测。[板端取数](../tools/app-test/src/main.cpp#L132-L135)
- 主程序无速度反馈时用上帧交给发送线程的最终命令。限速或置零后，`tick()` 返回值可能与它不同。上一轮结束时主程序显式给[发送线程](../README.md#速度发送线程)设置零速，同步清零这份记录。复位不会撤回发送线程已经取走的指令。
- [动作测试](../tests/README.md#动作库)已覆盖重复帧、同帧双目标、切换后缺测、搜索中首次锚定、平移换向时保持角不变、双向调距时的航向纠偏与死区、复位。

## 第一步核对范围

- 主机独立构建和视觉顶层的 `app` 目标均通过。现有速度发送线程测试通过 2/2。
- 主机和 MaixCAM 编译器分别检查了五个头文件的独立引用和公开接口的调用写法。第一步只声明状态机与五个动作，未链接调用。
- 用临时程序调用 `load_actions_config`，核对比赛仓和部署仓的配置、四项覆盖、缺项默认值、显式零值及文件打不开时的异常。第三步已将配置检查纳入[主机测试](../tests/actions_test.cpp)。
- 用 MaixCAM 工具链交叉编译主组件，复用已有 SDK 依赖库，链接生成板端视觉 App。未打包或上板运行。
