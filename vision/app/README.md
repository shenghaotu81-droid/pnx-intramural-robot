# app

MaixCAM 上的应用层：状态机 + 速度发送 + 串口。

- 用 pipeline 的输出（G2 名义姿态 `rvec` 和滤波后的位置 / 速度 / P）做决策。
- 调 adapter 库计算车体系位置、速度和目标 yaw，并按模式给出期望状态。[adapter 计算说明](../adapter/README.md#做法)
- 控制器（G5，`controller/` 库，通用）算出速度，经串口协议给 C 板发速度指令。[协议 v0.5](../../protocol/Serial-Communication-Protocol-v0.5.md)

## 组件

- [速度发送线程](include/speed_sender.hpp) 按固定周期把最新速度交给调用方注入的发送函数。控制逻辑负责更新速度，发送线程只取值和发送。[多线程笔记](docs/speed-sender-notes.md) · [测试说明](tests/README.md) · [测试报告](docs/speed-sender-test-report.md)
- 状态机与主程序待建，最后由主程序组装各组件。

## 速度发送线程

- 构造 `app::SpeedSender` 时传入发送一帧的函数。调用方保证 `period > 0`，默认 33 ms（约 30 Hz）。接入串口时可调用 [`Serial::send_velocity()`](../serial/README.md#行为)，实际发送频率须满足协议规定的至少 20 Hz。
- `start()` 启动后先取值发送，再等下一拍。首次创建线程失败时，调用线程等待固定 50 ms 后重试一次。再次失败会恢复停止状态并抛出第二次异常，调用方可直接再次启动。
- `set_velocity()` 可由任意线程调用。初值为零，启动前也可预设速度。每拍复制最新的完整速度，已取出的帧不受后续写入影响。发送函数抛出异常后仍按节拍取最新值。
- 调用方串行管理 `start()`、`stop()` 和析构。重复启动或停止均无副作用。`stop()` 和析构会等待线程退出，回调阻塞会延长等待。回调引用的对象须存活到线程退出，回调内不能停止或销毁发送器。
- 停止时不会额外发送零速，重新启动会沿用保留的速度。主循环暂停更新时，发送线程会继续发送上次的值。速度是否过期、何时置零由调用方决定。

## 状态

速度发送线程已通过独立主机测试，尚未接入板端主循环。当前板端视觉 App 继续用于 MARK 跟随全链路板测。启动时由应用配置分别启用 MARK 和 TAG 检测，两路可用时入口优先跟随 500 ms 内有位置量测的 MARK，MARK 未建轨或量测超时后跟随 AprilTag；Auto 下两种目标都没有可用位置时发送零平移。[MARK 平移保护回放](../docs/performance/implementation/follow-translation-freshness.md)

## 板端部署配置

构建前将应用检测配置复制到部署工程的 `config/`。安装后将该文件同步到板上的 `/root/config`，再启动应用。开发者说明提供复制命令、开关取值和板端日志路径。 [配置与日志](tools/app-test/README.md#运行)
