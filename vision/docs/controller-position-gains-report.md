# 控制器纵横向位置增益与速度前馈调整报告

跟随静止 MARK 时，车子接近目标后持续晃动。0.1.11 将位置 P 增益按纵横向拆开，增加共用的速度前馈系数，默认配置下与 `2f0025e` 的回归输出一致。0.1.12 将前馈系数也按车体系纵横向拆开，便于单独减小纵向前馈，保留横向跟随移动 MARK 的能力。晃动原因待实车对照确认。

[控制律](../controller/src/controller.cpp) · [配置定义](../controller/include/controller/config.hpp) · [加载器](../controller/src/config_loader.cpp) · [配置模板](../controller/config/controller.yaml) · [复测命令](../controller/tests/README.md#构建和运行)

## 控制律

车体系 x 向前、y 向左。令 `e = 实测位置 − 期望位置`，`p` 为目标实测位置。

- 先补偿自车运动，`v = 表观速度 + ω × p + 车速`，其中 `ω × p = ω·(−p.y, p.x)`。
- `vx = gain_x × e.x + feedforward_gain_x × v.x`，`vy = gain_y × e.y + feedforward_gain_y × v.y`。位置增益单位为 1/s，前馈系数无量纲。
- 缺表观速度时前馈为零，TAG 仍只走位置环。缺实测位置或期望位置时平移为零。动作库 [backup 方案](../app/README.md#做法)用 `gain_x` 调距，不加前馈。

`update()`、`update_yaw()` 和 `compute()` 的签名、航向滤波、航向控制及角速度覆盖逻辑不变。[板端入口](../app/tools/app-test/src/main.cpp)继续在启动时读取配置，目标选择、平移保护和发送逻辑不变。

## 配置迁移

比赛仓和部署仓的 `controller.yaml` 使用同一组默认值。

```yaml
position:
  gain_x: 3.0
  gain_y: 3.0
  feedforward_gain_x: 1.0
  feedforward_gain_y: 1.0
```

安装 0.1.12 后按[更新步骤](maixcam-app-update.md#3-同步改过的配置并启动)同步板上的 `/root/config/controller.yaml` 并重启。保留实车已调好的位置、航向及滤波参数。C++ 直接使用 `PositionConfig` 的调用方需按新成员重新编译。

- 从 0.1.11 升级，将 `position.feedforward_gain` 的原值分别写入 `feedforward_gain_x` 和 `feedforward_gain_y`，再删掉旧键。若原来已关闭前馈，两个新字段都要写 0。
- 从更早版本升级，将 `position.gain` 的原值分别写入 `gain_x` 和 `gain_y`，删掉旧键。两个前馈系数均取 1。
- 加载器不读取旧键。缺少哪一轴的字段，该轴对应参数就使用默认值。

## 分轴与前馈检查

[`position-gains`](../controller/tests/simulation.cpp) 取纵横增益 2 /s、4 /s，实测位置 (1, −0.5) m，期望位置 (0.75, −0.25) m。位置 P 为 (0.5, −1) m/s。表观速度 (0.25, 0.25) m/s，车速 (0.5, −0.25) m/s，角速度 0.5 rad/s，补偿后全量前馈为 (1, 0.5) m/s。

| 输入 | vx（m/s） | vy（m/s） |
| --- | ---: | ---: |
| 前馈系数 1 | 1.5 | −0.5 |
| 前馈系数 0.5 | 1.0 | −0.75 |
| 前馈系数 0 | 0.5 | −1.0 |
| 只关纵向前馈，横向取 1 | 0.5 | −0.5 |
| 只关横向前馈，纵向取 1 | 1.5 | −1.0 |
| 无表观速度 | 0.5 | −1.0 |
| 缺实测位置或期望位置 | 0 | 0 |

各组实测航向 0.25 rad，期望航向 0 rad，角速度指令均为 0.75 rad/s。[加载测试](../controller/tests/config_load_test.cpp)另核对两轴不同增益、纵横前馈系数分别取 0.5 和 0.25、只将纵向写零时横向保留默认值，以及文件打开异常。

## 回归结果

- 控制器 Release、Debug 的 CTest 均为 **9/9 通过**。与 0.1.11 对应的 `cb34498` 相比，原六项仿真和增益扫描输出逐字节一致。扫描仍用相同的两轴位置增益，保留 `kp` 输出列。
- 临时对照程序用[归档回放](performance/field/data/yaw_realign_follow_replay.csv)的 2917 帧时戳与原始 yaw，构造相同的平移输入，交替覆盖缺位置、缺速度和角速度覆盖。两轴前馈系数同取 0、0.5、1 时，与旧版相应设置的 vx、vy、角速度、平滑 yaw 和最后采用时刻逐帧一致。单关一轴时，该轴与全关结果一致，另一轴与全开结果一致。只给旧前馈键写 0 时，新版仍取两轴默认值。
- adapter 2/2、localization 1/1、app 2/2 通过，视觉顶层的 `app` 目标构建通过。按部署仓主组件清单和 C906 参数交叉编译 42 个源文件，链接生成 `app_test`。

## 发布包

在部署仓执行 `maixcdk release -p maixcam --toolchain-id default`，生成 `dist/app_test_v0.1.12.zip` 和 `dist/release_info_v0.1.12.yaml`。ZIP 校验通过，大小和 SHA-256 与发布信息一致。对照 0.1.11，包内 64 个文件中仅 `app_test`、`app.yaml` 和 `config/controller.yaml` 内容变化。包内 11 份配置均与部署仓一致。未上板安装或运行。

## 实车对照

保持相同起点、静止 MARK 和两轴位置增益，先以两轴全量前馈为基准。若主要是前后晃动，只将 `feedforward_gain_x` 改为 0，保持 `feedforward_gain_y` 为 1。若主要是左右晃动，则只关横向。观察改善后再试对应轴取 0.5。固定前馈系数后，每次只调一个轴的位置增益。最后用移动 MARK 复查跟随滞后和换向恢复。
