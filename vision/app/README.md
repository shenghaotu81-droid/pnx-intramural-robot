# app

MaixCAM 上的应用层：状态机（G3） + 串口。

- 用 pipeline 的输出（G2 名义姿态 `rvec` 和滤波后的位置 / 速度 / P）做决策。
- 调 adapter 库计算车体系位置、速度和目标 yaw，并按模式给出期望状态。[adapter 计算说明](../adapter/README.md#做法)
- 控制器（G5，`controller/` 库，通用）算出速度，经串口协议给 C 板发速度指令。[协议 v0.5](../../protocol/Serial-Communication-Protocol-v0.5.md)

## 状态

MARK 跟随入口已用于全链路板测，含超过 500 ms 无新位置量测时发送零平移的临时保护。正式 G3 待实现。 [测试入口](tools/app-test/README.md) · [FOLLOW 实施报告](../docs/performance/implementation/follow-translation-freshness.md)
