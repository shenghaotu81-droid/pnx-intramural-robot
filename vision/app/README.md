# app

MaixCAM 上的应用层：状态机 + 速度发送 + 串口。

- 用 pipeline 的输出（G2 名义姿态 `rvec` 和滤波后的位置 / 速度 / P）做决策。
- 调 adapter 库计算车体系位置、速度和目标 yaw，并按模式给出期望状态。[adapter 计算说明](../adapter/README.md#做法)
- 控制器（G5，`controller/` 库，通用）算出速度，经串口协议给 C 板发速度指令。[协议 v0.5](../../protocol/Serial-Communication-Protocol-v0.5.md)

## 组件

- `include/speed_sender.hpp`：速度发送线程。按固定周期（默认 33 ms，约 30 Hz）把最新速度交给注入的发送函数；速度由主线程通过 `set_velocity` 更新，发送线程只读状态、原样发送，不做决策。发送函数由调用方注入，正式 app 与联调工具注入串口发送，单元测试注入记录函数。
- 状态机与 main 组装待建，main 最后组装。

## 状态

正式 app 逐步搭建中：speed_sender 骨架已建，实现与测试待补。板端暂仍运行板端视觉 App 做 MARK 跟随全链路板测：启动时由应用配置分别启用 MARK 和 TAG 检测，两路可用时入口优先跟随 500 ms 内有位置量测的 MARK，MARK 未建轨或量测超时后跟随 AprilTag；Auto 下两种目标都没有可用位置时发送零平移。[MARK 平移保护回放](../docs/performance/implementation/follow-translation-freshness.md)

## 板端部署配置

构建前将应用检测配置复制到部署工程的 `config/`。安装后将该文件同步到板上的 `/root/config`，再启动应用。开发者说明提供复制命令、开关取值和板端日志路径。 [配置与日志](tools/app-test/README.md#运行)
