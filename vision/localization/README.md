# localization

定位状态库。存相对参照的朝向角和垂直距离：有量测时由调用方覆盖纠正，没量测时靠速度积分推算。库不知道参照是什么，不做滤波，不做判断。

## 接口

参照由调用方定义：一根参照法线和一条与法线垂直的参照线。状态只有两个量，都锚在参照上：

- `heading`（θ）：参照法线在车体系的方位角，rad。正对参照为 0，俯视逆时针为正。θ 为正表示车头相对正对方向偏右，左转 θ 即正对。积分后归一化到 [-π, π]。
- `lateral_distance`（d）是沿法线量取的有符号垂直距离，单位 m。沿法线正向移动时 d 减小，越过参照线后可为负。原地旋转和沿参照线平移不改变 d。

坐标系：车体系。+x 为车头朝向，+y 为车子左侧，+z 向上（右手系）。速度单位 m/s，角速度单位 rad/s（逆时针为正）。

```cpp
namespace localization
{
    struct State
    {
        double heading;          // rad，相对参照法线的朝向角，正对为 0，俯视逆时针为正
        double lateral_distance; // m，到参照线的垂直距离
    };

    class Localizer
    {
      public:
        // 锚定或纠正：用外界量测值覆盖当前状态。
        void set(const State &state);

        // 积分推算。vx、vy 为车体系线速度（m/s，x 前 y 左），omega 为角速度（rad/s，逆时针为正），dt 为秒。
        // 未锚定时不做任何事，dt <= 0 时不做任何事。
        void update(double vx, double vy, double omega, double dt);

        // 读当前状态，未锚定时为空。
        std::optional<State> state() const;

        // 清空锚定，回到未锚定状态。
        void reset();

      private:
        std::optional<State> state_;
    };
}  // namespace localization
```

- `set(state)` 原样复制两个量，首次调用完成锚定，后续调用覆盖旧状态。切换参照时调用方用新参照下的量测值重新 `set()`。角度归一化在有效积分时执行。
- `update(vx, vy, omega, dt)`：积分推算一步。未锚定时不做任何事；`dt <= 0` 时不做任何事。
- `state()` 返回当前状态的副本。未锚定时返回 `std::nullopt`，调用方应先检查是否有值。
- `reset()`：清空锚定，回到未锚定状态。

构造不需要参数。无配置文件，无可调参数。只用 C++17 标准库，无第三方依赖。调用方保证单线程调用，库内无锁。

## 做法

积分假设一个 `dt` 内的车体系速度 `vx`、`vy` 和角速度 `ω` 恒定。

- θ 的变化率恒定：`θ -= ω·dt`。车左转（ω 为正）时，固定法线在车体系的方位角减小。
- d 的变化率随 θ 转动：`ḋ = -(vx·cosθ + vy·sinθ)`。闭式积分：
  - ω ≠ 0：`Δd = vx·(sin(θ-ω·dt) - sinθ)/ω - vy·(cos(θ-ω·dt) - cosθ)/ω`
  - ω = 0：`Δd = -(vx·cosθ + vy·sinθ)·dt`
  - 实现中，`|ω| < 1e-9 rad/s` 时距离采用直线公式，角度仍按实际角速度更新。恰好等于阈值时采用圆弧公式。

恒速条件下，圆弧公式和零角速度的直线公式都是解析解。极小非零角速度下，直线近似会忽略这一步内法线方向的微小变化。圆弧公式在转角很小时也会受浮点舍入影响。实际推算还受输入速度误差和步内速度变化影响。[近零角速度验证](docs/test-report.md#近零角速度)

## 调用方责任

- 纠正值由调用方算好传入，库只覆盖，不融合、不滤波。θ 可读取[控制器的平滑 yaw](../controller/README.md#航向量测时刻)，由调用方判断量测是否可用。d 取目标位置在同一参照法线上的投影。目标在车体系位置为 (px, py) 时，`d = px·cosθ + py·sinθ`。正对时 `d = px`，斜对时应按投影计算。
- 速度输入只认数字：vx、vy、omega 的单位和坐标系与接口一致即可，来源由调用方决定。
- `dt` 由调用方算好传入，库不读时钟。
- 参照的定义和切换由调用方负责。库内没有模式和目标概念。

## 构建

笔记本独立构建后用 CTest 跑测试，命令见 [tests/README.md](tests/README.md)。视觉顶层工程已接入 `localization` 库目标。独立构建只依赖 CMake 和 C++17 工具链。

## 状态

- [接口](include/localization/localizer.hpp)和[实现](src/localizer.cpp)已完成。主机测试 8 组共 66 项检查通过，库与测试程序已通过 MaixCAM 交叉编译。板端应用接入与实机验证另行进行。[测试报告](docs/test-report.md)
