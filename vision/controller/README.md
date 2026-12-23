# controller

通用控制器库。给定期望状态算速度，与系和语义无关。

## 接口

坐标系：车体系（2D）。原点在车子中心，+x 为车头朝向（前进方向），+y 为车子左侧，+z 向上（右手系）。位置单位 m，速度单位 m/s，角度单位 rad（从 +x 轴起算，逆时针为正），角速度单位 rad/s。

`Controller::update()` 接收当前状态和期望状态，返回速度指令。需要在滤波后校正定位时，可分两步调用。所有量都在同一车体系内。

### 当前状态

```cpp
struct CurrentState {
    Vec2 car_velocity;                    // 车子相对地面的速度，车体系，m/s
    double car_angular_velocity;          // 车子绕 z 轴的角速度 ω，rad/s
    std::optional<Vec2> target_position;  // 目标实测位置，车体系，m
    std::optional<Vec2> target_velocity;  // 目标表观速度，车体系，m/s
    std::optional<double> target_heading; // 目标实测朝向，车体系，正对为 0，俯视逆时针为正，rad
};
```

- `car_velocity` / `car_angular_velocity`：板端视觉 App 优先使用本轮收到的最新一帧 C 板速度反馈 `0x0014`，本轮没有反馈时沿用上一次实际发送的速度指令。
- `target_position`：目标在车体系的实测位置（MARK/TAG 从 pipeline 来）。没有目标时（转着扫）留空。
- `target_velocity`：目标在车体系的表观速度，即目标位置在车体系里的变化率，G4 量出来的值。**注意：这是表观速度，不是目标相对地面的速度。** G5 内部用它 + ω × p + 车速算出目标相对地面的速度做前馈。MARK 有；TAG 没有（TAG 静止且无速度量测）；转着扫没有。
- `target_heading` 表示目标相对车头的实测 yaw。adapter 用安装外参将 G2 名义位姿的板面法线（模型 `+z`，朝板背）转到车体系，再取水平投影的方位角。正对为 0，法线偏向车左为正，缺少姿态观测时留空。[adapter 计算说明](../adapter/README.md#做法)

### 期望状态

```cpp
struct DesiredState {
    std::optional<Vec2> target_position;    // 目标期望位置，车体系，m
    std::optional<double> target_heading;   // 目标期望朝向，与实测朝向同一车体系和符号，rad
    std::optional<double> angular_velocity; // 期望角速度，rad/s
};
```

字段都是可选的，哪个字段在，就按哪个字段的意思动：

- `target_position`：目标应该在车体系的哪个位置（目标相对车子的期望位形，是固定偏移，不随车子移动而改变）。跟 MARK 时是兑换偏移；退 TAG 时是 TAG 应该在车前方的距离（x 正值）；平移到 TAG 时是 TAG 应该在的位置。只给朝向或只给角速度的动作留空。
- `target_heading`：目标应该在车体系的哪个朝向。对准 TAG / 跟 MARK 时给。只给位置或只给角速度的动作留空。
- `angular_velocity`：期望角速度。只在转着扫时直接给扫描转速 ω_scan；跟目标/对准/后退时留空，G5 从朝向误差算 ω。

### 输出

```cpp
struct Command {
    Vec2 velocity;            // 车子期望线速度 (vx, vy)，车体系，m/s
    double angular_velocity;  // 车子期望角速度 ω，rad/s
};
```

应用层按模式和位置量测时效决定实际发送值，再将线速度和角速度填入 `serial::VelocityCommand`，通过 `0x0001` 发送。 [板端入口](../app/tools/app-test/src/main.cpp)

### 航向滤波与速度计算

板端视觉 App 继续调用 `update(current, desired, heading_measurement_us)`。它先用 `current.target_heading` 调 `update_yaw()`，再将返回的平滑 yaw 传给 `compute()`。

需要用定位角 θ 控制时，按以下顺序调用[控制器接口](include/controller/controller.hpp)。

1. `update_yaw(raw_yaw, heading_measurement_us)` 只更新滤波器，返回平滑 yaw（rad）。缺测传 `std::nullopt`，清空重捕窗口，保留平滑值和最后采用时刻。
2. 调用方校正或推算出 θ，再调 `compute(current, desired, θ)`。航向 P 环直接用 θ，忽略 `current.target_heading`。指定 `desired.angular_velocity` 时仍直接输出该角速度。`compute()` 不改变滤波状态。

同一量测只滤一次。分步调用后无需再调 `update()`。[拆分与回归报告](docs/controller-split-report.md)

### 航向量测时刻

`update()` 的第三个参数和 `update_yaw()` 的第二个参数接收可选的单调微秒时戳。板端视觉 App 传入与 Pipeline 相同的相机读帧时戳。调用后可读取两个值。

- `Controller::smoothed_yaw() const` 返回滤波器的平滑 yaw（`double`，rad）。正对为 0，俯视逆时针为正。指定角速度覆盖输出时，仍可直接读取滤波值。
- `Controller::last_accepted_yaw_us() const` 返回最近一次采用的航向量测时刻。若该次量测未带时戳，返回 `std::nullopt`，平滑值仍会更新。

首次采用量测前和 `reset()` 后，平滑值为 0，时戳为空。拒收或缺测时，两者保持原值。单凭 0 无法判断目标是否正对。每帧都传时戳时，G3 可用同一单调时钟的当前时刻减去最后采用时刻，判断航向量测是否仍然有效。 [有界重捕方案](docs/yaw-reacquisition-plan.md)

### 与规则文档（V1.0.4 §3.3）的对应

- 跟 MARK（100% 固定 / 125% 随机固定 / 175% 匀速往复 / 225% 随机往复）：当前状态给目标位置 + 表观速度 + 朝向，期望状态给期望位置 + 期望朝向。四个档位用的字段相同，只是表观速度的值不同。
- 平移到 TAG：当前状态给 TAG 位置 + 朝向（速度缺失），期望状态给 TAG 期望位置 + 期望朝向。
- 对准 TAG：当前状态给 TAG 朝向，期望状态给期望朝向。
- 退 TAG：当前状态给 TAG 位置 + 朝向（速度缺失），期望状态给 TAG 期望位置（车前方正 x 值）。
- 转着扫 TAG/MARK：当前状态目标字段全空，期望状态只给期望角速度 ω_scan。
- 扫 RFID、1 分钟时限、自动/手动模式、矿石种类、隧道/台阶/插杆区：不是运动量，不进 G5 接口（G3 或机构负责）。

## 加载配置

`controller/config_loader.hpp` 声明了 `controller::ControllerConfig controller::load_controller_config(const std::filesystem::path &path)`。启动时调用 `controller::load_controller_config(config_dir / "controller.yaml")`，将结果传给 `Controller` 构造函数。文件打不开时抛出 `std::runtime_error`，消息为 `CONTROLLER_CONFIG_OPEN_FAILED:<路径>`，其中路径为调用方传入的文件路径。缺少整组或组内某个字段时，对应参数保留结构体默认值。

加载器使用 OpenCV core 的 `FileStorage` 读取 YAML，库私有链接 `opencv_core`，公共头文件只用 C++17 标准库。部署时将模板复制到配置目录，修改增益或 yaw 滤波参数后重启生效。[配置模板](config/controller.yaml) · [加载器验证报告](docs/config-loader-report.md)

| `position` 字段 | 默认值 | 作用 |
| --- | --- | --- |
| `gain_x` | 3.0 /s | 纵向位置 P 增益，车体 x 轴 |
| `gain_y` | 3.0 /s | 横向位置 P 增益，车体 y 轴 |
| `feedforward_gain_x` | 1.0 | 纵向速度前馈系数，无量纲 |
| `feedforward_gain_y` | 1.0 | 横向速度前馈系数，无量纲 |

每轴前馈系数取 0 关闭该轴前馈，取 1 保留全量前馈。旧键 `position.gain` 和 `position.feedforward_gain` 不再读取。已有调参时，把各自的原值分别写入对应的 `_x`、`_y` 字段，删掉旧键。C++ 调用方也要按新成员重新编译。[位置增益与前馈调整报告](../docs/controller-position-gains-report.md)

`yaw_filter.reacquire_spread_rad` 默认 `0.05`，表示重捕窗口内允许的最大两两包角差，单位为 rad。缺少该键时沿用默认值。确认帧数固定为三，重捕单步上限由 `alpha * gate_threshold` 推得。 [配置模板](config/controller.yaml) · [有界重捕实施报告](../docs/performance/implementation/controller-yaw-reacquisition.md)

## 做法

- 实测位置和期望位置齐全时，取 `e = 实测位置 − 期望位置`。缺任一位置时，平移指令为零。
- 有表观速度时，先算 `v = 表观速度 + ω × p + 车速`，其中 `ω × p = ω·(−p.y, p.x)`。缺表观速度时取 `v = (0, 0)`。
- 车体系速度为 `vx = gain_x × e.x + feedforward_gain_x × v.x`、`vy = gain_y × e.y + feedforward_gain_y × v.y`。航向环仍使用 `heading.gain`。
- 不做坐标变换、不解释语义。变换和期望状态由调用方（adapter/ 库）给。

## 覆盖的动作

跟 MARK、退 TAG、对准 TAG、转着扫 TAG，都是"把某个状态量调到期望值"，都走这个库。

## 状态

- 生产控制器实现前馈、位置 P、航向 P，以及带有界重捕的 yaw 门控 EMA。可直接读取平滑 yaw 和量测采用时刻。 [有界重捕实施报告](../docs/performance/implementation/controller-yaw-reacquisition.md)
- [仿真报告](docs/sim-report.md)中的 Kp 同时用于纵横两轴，两轴前馈系数均取 1。推荐起点为两轴位置增益和航向增益各 3 /s。
- [板端视觉 App](../app/README.md) 已接入串口 `0x0001` 输出，跟随工具仍调 `update()`。[正式主程序](../app/README.md#正式主程序)通过[动作库](../app/README.md#做法)分步调用航向滤波和速度计算。仿真推荐增益仍需实车复核。

独立构建控制器后可用 CTest 运行仿真 harness，构建命令与场景说明见 [tests/README.md](tests/README.md)。
