# 陀螺库接口说明

## 定位

gyro 库通过 MaixCDK I2C 接口读取 MaixCAM-Pro 板载 QMI8658，提供车体竖直转轴角速度。只开启陀螺仪，量程 ±256 °/s，芯片采样频率 250 Hz。板载器件使用 I2C4，地址 0x6B。 [Sipeed 板载器件说明](https://wiki.sipeed.com/maixpy/doc/en/ext_dev/qmi8658.html) · [QMI8658C 数据手册](https://www.qstcorp.com/upload/pdf/202210/13-52-27%20QMI8658C%20Datasheet%20Rev%20A%20%281%29.pdf)

## 接口

```cpp
namespace gyro
{
    GyroConfig load_gyro_config(const std::filesystem::path &path);

    class Gyro
    {
      public:
        explicit Gyro(const GyroConfig &config);
        ~Gyro();
        void calibrate();
        std::optional<double> read();
    };
} // namespace gyro
```

- 构造时打开并配置板载器件，失败抛 `std::runtime_error`。直接构造时传有效配置。 [配置结构](include/gyro/config.hpp) · [读取接口](include/gyro/gyro.hpp)
- `calibrate()` 在启动时调用。车体保持静止，从所选轴按 5 ms 间隔取样，均值作为本次运行的零偏。读失败抛 `std::runtime_error`。默认从启用芯片到校准完成约 1.2 s，另有 I2C 操作耗时。
- 校准后调用 `read()`，先扣除零偏、按符号换算为 rad/s，再乘 `scale`，俯视逆时针为正。读取失败返回空，实测零值有效。

## 配置 gyro.yaml

缺项使用结构体默认值。文件打不开、轴名或参数无效时报错。板端读取 `/root/config/gyro.yaml`。 [配置模板](config/gyro.yaml)

| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `axis` | `z` | 车体竖直转轴对应的芯片轴，取 `x`、`y` 或 `z` |
| `sign` | `1` | 左转时该轴读数为正填 `1`，为负填 `-1` |
| `calibration_samples` | `200` | 启动零偏校准样本数，取正整数 |
| `scale` | `1.0` | 角速度比例修正系数，取有限正数 |

### 比例标定

用[陀螺测试工具](tools/gyro_test/README.md)确认静止时角度基本不漂、左转为正。按已知角度分别左转和右转，记录每次转动前后的累计角度差。用相同单位比较，左右多次测出的比例接近时，按下式修正。

```text
新 scale = 原 scale × 实际转角的绝对值 / 显示角度差的绝对值
```

例如原值为 1.0，实际转过半圈（π rad），显示角度变化 3.10 rad，则设为 1.0134。修改板上 `/root/config/gyro.yaml` 后重启，换一个转角复测。静止漂移先检查零偏，正反向或不同转速的比例差异大时先排查缺测和转角基准。 [标定与打包报告](docs/gyro-scale-report.md)

## 主程序接入

发送线程启动后保持零速并完成一次静止校准。有效 Auto 帧只读取一次，角速度依次选用校准后陀螺读数、本轮最后一条电控反馈、上一帧仍有效的最终命令。最后一级过期或还没有命令时取零。`scale` 只作用于陀螺读数。启动失败记录原因并使用后两层。运行中读取失败只影响当前帧。该角速度同时进入定位积分、控制器旋转前馈补偿和方位预测。 [正式入口](../app/main.cpp) · [主程序设计](../app/docs/main-design.md#逐帧顺序)

## 构建与测试

板端库随正式程序在部署仓使用 MaixCDK 交叉编译，MaixCDK 头文件只在实现中使用。 [打包命令](../docs/maixcam-app-update.md#2-打包并安装)

在比赛仓根目录执行主机测试。测试目标用模拟 I2C 接口运行生产读取和配置加载代码。

```sh
cmake -S vision/gyro -B build/gyro-test -DCMAKE_BUILD_TYPE=Release
cmake --build build/gyro-test --target gyro_test --parallel
ctest --test-dir build/gyro-test --output-on-failure
```

[实施、回归与安装包报告](docs/gyro-implementation-report.md)

## 板端测试工具

独立工具显示静止校准后的角速度与累计角度，可用于核对轴向、符号和已知转角。 [构建与运行](tools/gyro_test/README.md)
