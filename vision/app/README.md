# app

MaixCAM 上的应用层。正式主程序按比赛流程选动作，动作库计算速度，发送线程定拍发给 C 板。

- MARK 取 pipeline 的 G2 名义姿态 `rvec` 和 G4 位置、表观速度。TAG 直接取 G2 本帧位姿。
- 调 adapter 库计算车体系位置、速度和目标 yaw，并按模式给出期望状态。[adapter 计算说明](../adapter/README.md#做法)
- 控制器（G5，`controller/` 库，通用）算出速度，经串口协议给 C 板发速度指令。[协议 v0.5](../../protocol/Serial-Communication-Protocol-v0.5.md)

## 组件

- [速度发送线程](include/speed_sender.hpp) 按固定周期把最新速度交给调用方注入的发送函数。控制逻辑更新速度和截止时刻，发送线程到期发零速。[多线程笔记](docs/speed-sender-notes.md) · [测试说明](tests/README.md#速度发送线程) · [测试报告](docs/speed-sender-test-report.md)
- 主程序选择动作和目标，[动作库](#动作库)维护定位状态并返回速度指令。[接口](include/state_machine.hpp) · [方案核对报告](docs/actions-plan-report.md) · [实施报告](docs/actions-implementation-report.md) · [测试说明](tests/README.md#动作库) · [测试报告](docs/actions-test-report.md)
- [正式主程序](#正式主程序)组装各组件，负责一轮 Auto 的阶段转移、投放和速度限制。[主程序设计](docs/main-design.md) · [骨架报告](docs/main-skeleton-report.md) · [实施报告](docs/main-implementation-report.md) · [测试说明](tests/README.md#正式主程序) · [测试与打包报告](docs/main-test-report.md) · [跟随与摆扫改动](docs/main-follow-implementation-report.md)

## 正式主程序

[main.cpp](main.cpp) 中的 `run()` 从组装到显示分七块。启动默认 Manual，目标为 MARK。Manual 和 Fault 按当前阶段继续单路检测，持续发零速，不更新动作库、不推进流程。开启显示时可看模式、目标、检测框、车体系观测和速度。非 Auto 进入 Auto 时[换轮](#换轮)，重新取帧，本轮只投一颗。[逐帧顺序](docs/main-design.md#逐帧顺序) · [阶段转移](docs/main-design.md#阶段转移)

| 要看什么 | 代码位置 | 行为 |
| --- | --- | --- |
| 串口和换轮 | `poll`、`handle_delivery` | 取图前和处理后各轮询至空。先处理取消再驱动重发。处理图像期间跨轮就丢掉该帧 |
| 进场直行 | `start_round`、`finish_enter_drive` | 实车配置 0.30 m/s × 1.50 s，陀螺保初始航向。任一项为 0 就跳过。直行期间跳过管线，命令到期由发送线程归零 |
| 选目标和取数 | `step_for`、`measured_pose`、`observation` | 进场至投放后对正只开 MARK，之后只开 TAG。MARK 实测须 G2 唯一位姿和 G4 量测均与图像同帧。TAG 白名单只配出口 ID。RFID 对位可从最近实测 TAG 推算短时缺测 |
| 搜索和丢检 | [round.cpp](src/round.cpp) 的 `check_timeout`、`scan_omega` | MARK 预测可跟随，新鲜度到期当帧转搜索。TAG 只横移找一次。卡边复用旋转搜索。开局按时间换向。MARK 重找扫丢失侧一趟、转正、横扫往返，仍未重获则向右找 TAG，右移超时后先左转扫全区 |
| 投放和退出 | `count_window`、`send_deliver`、`confirm_stage` | 每个有效自动帧调用一次 `update` 和 `tick`。用更新后的定位判断，当帧满足投放帧数就发指令。连续确认的阶段转移下一帧生效。TAG 对正还须位置到位。退出按二维位置对准 RFID，停稳后交替前后、左右重试，电控切出 Auto 时结束 |
| 下发和显示 | `sender.set_velocity`、`show_target` | 平移取本轮反馈或上帧有效命令，角速度优先取板载陀螺。显示本帧实际执行的阶段和电控回传速度 |

### 角速度输入

正式入口启动时保持车体静止，发送线程发零速，板载陀螺校准一次。每个有效 Auto 帧按陀螺读数、本轮电控反馈、上一帧有效最终命令的顺序取角速度，最后一级过期取零。启动失败时记录原因并使用后两层。定位、本轮里程与保角、前馈补偿和方位预测共用这一值。角速度比例 [`scale`](../gyro/README.md#比例标定) 仅作用于陀螺读数。 [陀螺配置与读取](../gyro/README.md) · [部署与验证](../gyro/docs/gyro-implementation-report.md)

### 配置与单帧计算

- [主程序配置](include/app_config.hpp)由 [`app::load_app_config(path)`](include/app_config_loader.hpp) 从 [app.yaml](config/app.yaml) 读取。省略的字段沿用默认值，文件打不开时抛 `std::runtime_error` 并带路径。显示开关用 1/0。[配置说明](docs/main-design.md#主程序配置)
- [投放窗口](src/deliver_window.cpp)的 `in_deliver_window` 返回本帧位置、航向和表观速度的误差与分项结果。`Round::count_window` 合入实测、等窗口状态和电控可投标志，累计连续帧。位置和包角后的航向误差含容差边界，速度模长须严格低于上限。缺速度、预测或断帧均中断计数。[投放条件](docs/main-design.md#投放)
- Follow 先按实际帧周期平滑。所有动作随后做近距投影和两轴限速。实测 Follow 再预测方位。`bearing_lookahead_s` 默认 0.2 s，设为 0 时用一帧，任一方位界设为 0 时关闭方位限制。搜索、Align 和 Backup 跳过平滑与方位预测。[速度计算](src/limits.cpp) · [计算说明](docs/main-design.md#速度限制)
- 开局未锚定时按 adapter 的 +0.2 rad/s 先转 2.5 s，之后每 5 s 换向。进场锚定后的摆扫和 TAG 旋转搜索共用 ±0.50 rad 角度界。MARK 重找用 0.2 rad/s 向丢失侧扫 1.0 rad，回正后按路程横扫往返。卡边须实测回到方位界内再确认。[搜索与丢检](docs/main-design.md#搜索与丢检)
- MARK 和 TAG 跟随、TAG 旋转重找时，已锚定就取命令和车速中较快的法向接近分量预测距离，预计越过近距线才预留退速。`approach_lookahead_s` 默认 0.2 s，0 只看当前 d。切到 TAG 后首次校正前沿用 MARK 参照线，缺测时按推算距离处理。退速本身受轴限约束，剩余三量同比缩放。卡边压停时仍可退。进场搜索、MARK 重找、横移、对正和 RFID 对位只限制继续靠近。[方位前瞻与退让报告](docs/main-bearing-lookahead-report.md)

投放等待独立于 MARK 跟随和搜索。ACK 后等 `Delivered`，失败或超时从零重数窗口。`CannotDeliver` 清除可投状态。本轮 `Delivered` 优先退出，早于 ACK 时也生效。切出 Auto 或收到这两种事件时[取消本地重发](../serial/README.md#行为)，已发指令无法撤回。**上板前须确认电控能防止新序号重复触发投放。** [联调条件](docs/main-design.md#联调条件)

[视觉顶层构建](CMakeLists.txt)分别生成正式入口 `main` 和[跟随工具](tools/app-test/README.md#构建)。独立构建 `vision/app` 只编组件库和[主机测试](tests/README.md#运行)。

### Auto 逐轮日志

正式程序在板上 `/root/config/app.yaml` 读取 `log_enabled`。部署仓调试基线为 **1**，通用模板和缺省值为 **0**。改后重启。每轮进入 Auto 新建 `/root/logs/auto_年月日_时分秒.csv`，切出后后台刷盘关闭。同秒重入追加编号，旧文件保留。比赛可设 `log_enabled: 1`、`display_enabled: 0`，保留逐轮数据。关闭日志时不读快照、不建目录、不启写线程。

退出 Auto 后在电脑上导出，地址换成板端 IP。

```sh
scp 'root@192.168.1.50:/root/logs/auto_*.csv' .
```

先读文件头的实际参数，分析时跳过以 `#` 开头的行。`row_type=frame` 对应一次有效控制，`event` 记录模式、阶段、串口消息和投放。检查没投的原因先筛 `FOLLOW_MARK`，对照 `measured`、`x_ok`、`y_ok`、`heading_ok`、`speed_ok`、`deliverable` 和 `delivery_before`。窗口满帧时保留清零前计数，结合 `Deliver` 或 `DeliverSendFailed` 事件判断首发。 [字段与时间口径](docs/main-design.md#逐轮日志) · [测试与打包](docs/main-auto-log-report.md)

## 速度发送线程

- 构造 `app::SpeedSender` 时传入发送一帧的函数。调用方保证 `period > 0`，默认 33 ms（约 30 Hz）。接入串口时可调用 [`Serial::send_velocity()`](../serial/README.md#行为)，实际发送频率须满足协议规定的至少 20 Hz。
- `start()` 启动后先取值发送，再等下一拍。首次创建线程失败时，调用线程等待固定 50 ms 后重试一次。再次失败会恢复停止状态并抛出第二次异常，调用方可直接再次启动。
- `set_velocity(velocity)` 可由任意线程调用，默认长期有效。初值为零，启动前也可预设速度。每拍复制最新的完整速度，已取出的帧不受后续写入影响。发送函数抛出异常后仍按节拍取最新值。
- `set_velocity(velocity, valid_until)` 一起更新速度和单调时钟截止时刻。正式入口按 `camera_failure_timeout_s` 设置期限，默认 0.5 s。即使相机读取阻塞，到期后的第一拍起也持续发零速，下一条有效命令到来时恢复。无反馈时的车速回退使用同一截止时刻。
- 调用方串行管理 `start()`、`stop()` 和析构。重复启动或停止均无副作用。`stop()` 和析构会等待线程退出，回调阻塞会延长等待。回调引用的对象须存活到线程退出，回调内不能停止或销毁发送器。
- 停止时不会额外发送零速，重新启动会沿用保留的速度和截止时刻。

## 动作库

每帧只执行一个动作。主程序负责动作切换与组合、投放判断和 mode/event 处理。

### 接口

[动作类型](include/actions_types.hpp)和[状态机](include/state_machine.hpp)在 `app` 命名空间下。目标沿用 [adapter::Target](../adapter/include/adapter/types.hpp)。

```cpp
namespace app
{
    struct ActionsConfig;

    enum class Action { Follow, SearchRotate, SearchLateral, Align, Backup };

    enum class YawResult { Missing, Skipped, Rejected, Accepted };

    struct ActionInfo
    {
        std::optional<double> yaw;                  // 滤波前的车体系航向，rad
        YawResult yaw_result = YawResult::Missing; // 本帧航向处理结果
        bool distance_valid = false;               // d 已切到本目标参照线
        controller::DesiredState desired{};        // 横移时含保持角
    };

    struct TargetObservation
    {
        std::optional<cv::Vec3d> position_camera; // 目标位置，相机系，m
        std::optional<cv::Vec3d> velocity_camera; // 目标表观速度，相机系，m/s，TAG 无
        std::optional<cv::Vec3d> rvec;            // 目标 rvec，相机系
        std::optional<std::int64_t> stamp_us;     // 检出时刻，单调微秒，无检出时为空
    };

    struct Input
    {
        TargetObservation mark;        // MARK 观测
        TargetObservation tag;         // TAG 观测
        controller::Vec2 car_velocity; // 车速，车体系，m/s
        double car_angular_velocity;   // 车角速度，车体系，rad/s
        std::int64_t now_us;           // 当前时刻，与 stamp_us 同一单调时钟，微秒
    };

    class StateMachine
    {
      public:
        // 三份配置构造时传入：动作参数、adapter 期望值、控制器增益。
        StateMachine(const ActionsConfig &config,
                     const adapter::AdapterConfig &adapter_config,
                     const controller::ControllerConfig &controller_config);

        // 每帧先更新感知、车速和时间戳。
        void update(const Input &input);

        // 设置平移搜索速度（车体系 vy，m/s，向左为正）。换向时保持角不变。
        void set_search_lateral_velocity(double velocity);

        // 选动作和对象执行，返回命令速度。
        controller::Command tick(Action action, adapter::Target target);

        // 读取上次 tick 的航向处理结果、距离有效性和动作期望值。
        const ActionInfo &action_info() const;

        // 清定位锚定、航向滤波和内部状态。重新进入兑换区时调用。
        void reset();

        // 定位状态 θ+d，未锚定时为空。
        std::optional<localization::State> state() const;

        // 该目标距上次检出的秒数，从未检出为空。
        std::optional<double> freshness(adapter::Target target) const;

        // 该目标车体系位置，可含 MARK 预测位置。无位置时为空。
        std::optional<controller::Vec2> target_position(adapter::Target target) const;

        // 该目标车体系表观速度，供投放、限幅和显示。无速度时为空。
        std::optional<controller::Vec2> target_velocity(adapter::Target target) const;
    };
}  // namespace app
```

- 每帧先 `update(input)` 分别缓存 MARK 和 TAG 的观测，更新车速和时间戳。再 `tick(action, target)`，只用所选目标校正定位，执行动作并返回速度指令。backup 支持 MARK 和 TAG，当前退出流程只对 TAG 使用。
- `stamp_us` 对应本次检出。调用方保证用于校正的位置和姿态来自同一帧。用预测或缓存位置跟随时，不给旧位置配上新姿态和新时戳。只运行一种检测时，另一路观测留空。
- 平移搜索速度初值取 `ActionsConfig::search_lateral_velocity`。主程序需要调速或换向时，在 `tick()` 前调 `set_search_lateral_velocity(velocity)`。新值从下一次执行 search_lateral 起生效，沿用到再次设置，不改写 YAML。
- `car_velocity` / `car_angular_velocity` 由主程序传入。本帧有速度反馈用最新反馈，否则用上一帧交给发送线程的最终命令，命令过期后用零速。
- `state()` 返回定位状态 θ 和 d，未锚定时为空。MARK 和 TAG 的法线同向，换目标保留 θ。新目标首次校正前，d 仍对应原参照线，不能用于新目标的 backup。
- `freshness(target)` 返回距该目标上次检出的秒数，从未检出时为空。预测和沿用旧量测不刷新检出时刻。主程序据此判断量测时效，决定何时切换动作。
- `target_position(target)` / `target_velocity(target)` 分别返回指定目标的车体系位置和表观速度，供到位、投放、限幅和显示使用。缺哪项就返回空。MARK 预测也可有值，主程序另判本帧实测资格。
- 重新进入兑换区时调 `StateMachine::reset()`，换目标不调。复位清除定位锚定、航向滤波状态、平移保持角、上帧命令、两路观测、新鲜度及去重和计时用的时戳。保留当前配置，包括已设置的平移搜索速度。

### 配置

```cpp
namespace app
{
    // 以下默认值待实车调。
    struct ActionsConfig
    {
        double search_lateral_velocity = -0.1;    // 平移搜索速度，m/s，向右为负
        double heading_deadband = 0.05;           // 静态动作航向死区，rad
    };
}  // namespace app
```

[actions_config.hpp](include/actions_config.hpp) 定义配置，[actions_config_loader.hpp](include/actions_config_loader.hpp) 声明 `app::ActionsConfig app::load_actions_config(const std::filesystem::path &path)`。文件打不开时抛 `std::runtime_error`，省略字段保留默认值。配置文件为 [config/actions.yaml](config/actions.yaml)。

### 做法

- MARK 和 TAG 分别按 `stamp_us` 去重，检出新鲜度独立计时。同一量测最多参与一次航向滤波和一次定位校正。重复或倒序量测跳过滤波，保留重捕窗口。无时戳或新帧缺 yaw 时打断重捕。
- 两个目标共用一个航向滤波器。切换目标时先调 `update_yaw(std::nullopt)` 清空重捕窗口，保留平滑 yaw 和最后采用时刻。只有比最后采用时刻更新的量测才调 `update_yaw(raw_yaw, stamp_us)`。换目标后，同刻或更早的 yaw 不能用来校正新目标的 d。
- 仅当所选目标有同帧位置且本帧 yaw 被滤波器采纳时，用平滑 yaw 作 θ，按车体系位置投影 `d = px·cosθ + py·sinθ`，一并校正[定位状态](../localization/README.md#接口)。其余帧按车速、角速度和 `dt` 积分。θ 与控制器角同一物理量且为其超集，统一作角度来源喂航向环。
- `dt` 取相邻两次 `now_us` 之差换算为秒。首帧和 `reset()` 后首帧取零，积分步长上限为 0.2 s。新鲜度按实际时间差计算。
- 定位更新后，航向环通过 [`compute(current, desired, θ)`](../controller/README.md#航向滤波与速度计算) 使用当帧 θ。同一帧不再调控制器的 `update()`。
- follow 和 align 经 adapter 取期望状态，由控制器算速度。follow 边走边对，不加航向死区。已锚定但缺位置时，动作输出零平移，继续按 θ 控航向。主程序随后按定位距离处理退让。align 只转不移。未锚定时，follow 有位置就只平移，无位置给零速，align 给零速。
- SearchRotate 更新定位后直接返回 adapter 的 `scan_angular_velocity`，平移为零。主程序只在开局未锚定时使用该转速，其他旋转搜索用 `search_angular_velocity_radps`。方向、范围和计时归 [Round](src/round.hpp)。
- search_lateral 按当前设定的速度平移。已锚定时保持进入动作时的 θ。未锚定时角速度为零，平移中首次锚定就保持当时的 θ。换向时保持角不变，离开该动作时清除保持角。主程序负责计时、限距，决定何时换向或停止。
- backup 双向调距并保角。没有当前目标的有效 d 时，线速度和角速度都为零。
  - 纵向按 `vx = position.gain_x × (d - d_ref)` 调距，期望距离 `d_ref` 取 adapter 的 `backup_target_position.x`，增益取控制器的纵向位置 P 增益。不加前馈，`vy` 为零。
  - 航向 P 环用 θ 算角速度，期望航向取 adapter 的 `backup_target_heading`，默认 0 rad（正对）。
- align、search_lateral 和 backup 共用航向死区。航向误差归一化到 [−π, π] 后，绝对值小于 `heading_deadband` 就给零角速度，平移不受影响。

### 依赖与构建

动作库依赖 adapter、controller、localization 和 OpenCV。调用方把 pipeline 结果转成 `Input`，动作库不依赖串口和 pipeline。[动作内部接口](src/actions.hpp)只在库内使用。

动作库、速度发送线程、主程序配置、投放窗口和速度限制编入同一个 [`app` 目标](CMakeLists.txt)。独立构建会引入 adapter、controller 和 localization，需要 C++17、OpenCV 和线程库。从仓库根目录执行以下命令。

```sh
cmake -S vision/app -B build/app -DCMAKE_BUILD_TYPE=Release
cmake --build build/app --target app
```

## 换轮

上一轮结束时，主程序用 `sender.set_velocity({0.0, 0.0, 0.0})` 置零，并清零用于车速回退的上帧命令。重新进入兑换区时，在处理首帧前分别调 [`pipeline.reset()`](../pipeline/README.md#换轮复位) 和 `StateMachine::reset()`，清除主程序保留的上轮观测、丢失侧、扫向、计时和事件标志。管线保留检测开关，由主程序选好本轮要开的检测。同一轮切换 MARK 和 TAG 时不做整轮复位。

## 状态

[正式主程序](main.cpp)已接入部署工程，应用 ID 为 `pnx_vision`，显示名为 **PNX 视觉**。主机测试、主循环回放和 MaixCAM 打包通过，实车联调待完成。[测试与打包报告](docs/main-test-report.md) · [跟随与摆扫改动](docs/main-follow-implementation-report.md) · [1.0.6 搜索与退让](docs/main-search-recovery-report.md) · [1.0.7 逐轮日志](docs/main-auto-log-report.md) · [1.0.8 进场直行](docs/main-enter-drive-report.md) · [1.0.9 赛前实施报告](docs/main-match-report.md) · [1.0.10 对称摆扫界](docs/main-scan-bounds-report.md) · [实车联调](../docs/maixcam-app-next-steps.md)

[状态机](src/state_machine.cpp)、[动作计算](src/actions.cpp)和[配置加载器](src/actions_config_loader.cpp)已接入正式主程序。主机和 MaixCAM 交叉构建通过。[动作库专项测试](tests/actions_test.cpp) 10 组通过。[实施报告](docs/actions-implementation-report.md) · [测试报告](docs/actions-test-report.md)

速度发送线程由正式程序和[跟随工具](tools/app-test/README.md)共用。工具独立打包，保留原跟随逻辑。两路检测均开启时，优先跟随 500 ms 内有位置量测的 MARK，MARK 未建轨或量测超时后跟随 AprilTag。Auto 下两种目标都没有可用位置时发送零平移。[MARK 平移保护回放](../docs/performance/implementation/follow-translation-freshness.md)

## 板端部署配置

部署工程根目录的 `app.yaml` 是打包清单。`config/` 随包安装，程序实际读取 **`/root/config`**。首次使用正式程序时补齐[主程序配置](config/app.yaml)和[动作配置](config/actions.yaml)，保留板上已有标定、检测阈值和控制器参数。上板前按[联调条件](docs/main-design.md#联调条件)核对电控防重、出口 TAG 和后退距离。[首装](../docs/maixcam-app-first-build.md) · [升级与回退](../docs/maixcam-app-update.md)

正式程序按阶段选检测目标，启动失败和[逐轮日志](#auto-逐轮日志)写入错误追加到 `/root/app.log`。跟随工具另读自己的检测开关，保留逐帧调参日志。两个应用可共存，共用各库配置，切换前先退出正在运行的应用。[工具配置与历史包](tools/app-test/README.md#构建) · [导出调试数据](tools/app-test/README.md#导出调试数据) · [跟随日志报告](docs/follow-log-report.md)
