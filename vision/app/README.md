# app

MaixCAM 上的应用层：状态机（G3） + 串口。

- 用 pipeline 的输出（G2 名义姿态 `rvec` 和滤波后的位置 / 速度 / P）做决策。
- 调 adapter 库计算车体系位置、速度和目标 yaw，并按模式给出期望状态。[adapter 计算说明](../adapter/README.md#做法)
- 控制器（G5，`controller/` 库，通用）算出速度，经串口协议给 C 板发速度指令。[协议 v0.5](../../protocol/Serial-Communication-Protocol-v0.5.md)

## 状态

`app-test` 已用于 MARK 跟随的全链路板测。当前入口优先跟随 500 ms 内有位置量测的 MARK，并支持在 MARK 未建轨或量测超时后跟随 AprilTag。Auto 下，两种目标都没有可用位置时发送零平移。正式 G3 待实现。 [测试入口](tools/app-test/README.md) · [MARK 平移保护回放](../docs/performance/implementation/follow-translation-freshness.md)
