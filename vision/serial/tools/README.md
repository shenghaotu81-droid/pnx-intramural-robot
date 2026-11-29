# serial tools

串口联调的测试程序（上板子的 app）。在比赛 app 接线之前，先用它验证 MaixCam 与控制板之间的串口链路。

联调程序计划命名为 `serial_link_test`，待实现。它将作为板端 MaixCDK 应用，调用串口库的公开接口与控制板固件联调。[板端源码审核报告](../docs/serial-review.md)

## 验证范围

| 检查项 | 内容 |
| --- | --- |
| 发速度 | 发 0x0001 速度帧，控制板收到并执行 |
| 发动作 | 发 0x0002，收到 0x0012 ACK；ACK 丢了按协议重发 |
| 收模式/事件 | 收到 0x0011 模式、0x0013 事件，库自动回 0x0003 ACK |
| 收速度反馈 | 收到 0x0014 速度反馈，数值换算正确 |
| 坏帧 | 坏 CRC 的帧丢弃，解析回到等 SOF，不卡死 |

## 构建与上板

MaixCDK 应用，部署路线与采集工具相同（`scp` 传包 + `app_store_cli install`，或 `maixtool deploy`），见 [C++ 采集与部署](../../tools/capture_cpp/README.md)。
