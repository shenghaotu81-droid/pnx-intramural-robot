# serial 板端源码审核报告

审核仓库 `9d1dd0b` 的 `serial.cpp` 和本地 MaixCDK `83f8b8d456813932526601a40757bdafe452e718`。使用 MaixCam 的 Xuantie RISC-V musl GCC 10.2.0、SDK 头文件和采集工具生成的 `global_config.h`，将 `serial.cpp` 交叉编译为 RISC-V ELF 对象，通过。应用链接和 UART 收发仍需上板联调。 [串口库接口](../README.md) · [v0.4](../../../protocol/Serial-Communication-Protocol-v0.4.md) · [v0.5](../../../protocol/Serial-Communication-Protocol-v0.5.md)

v0.5 沿用 v0.4 的帧格式、消息定义和 ACK 范围，去重改为比较每个可靠消息 ID 的序号和数据。以下涉及 SDK 行为的结论以固定版本源码为准。

## 逐项核对

| 路径 | 结果 |
| --- | --- |
| 构造及析构 | MaixCam 后端接受 A18→UART1_RX 和 A19→UART1_TX。UART 构造默认 8N1、无流控，模板使用 UART1 对应的 `/dev/ttyS1` 和 115200。SDK 对非空设备名自动打开，库额外拒绝空设备名导致的未打开状态，并对 pinmap 和打开错误附加阶段信息。UART 析构关闭端口。 [pinmap 头文件](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/peripheral/include/maix_pinmap.hpp#L31-L38) · [MaixCam 引脚后端](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/peripheral/port/maixcam/maix_pinmap.cpp#L414-L455) · [UART 构造签名](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/peripheral/include/maix_uart.hpp#L83-L101) |
| 写入及序号 | 21 B 速度帧、10 B 动作帧和 12 B ACK 共用 `uint8_t` 发送序号，自然回绕。SDK 头文件声明负错误码，固定版本 Linux 后端实际还返回正的 `ERR_NOT_OPEN=6` 和 `ERR_IO=14`。当前 `write_all()` 显式拦截两者，21 字节速度帧的首次写错误会直接抛出。错误码的枚举转换与 `to_str` 签名吻合。 [写入声明](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/peripheral/include/maix_uart.hpp#L161-L169) · [写入后端](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/peripheral/port/linux_common/maix_uart.cpp#L399-L423) · [maix_err.hpp](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/basic/include/maix_err.hpp#L20-L71) |
| 收发 ACK | `0x0012` 须有 3 字节 payload，且被确认的 cmd_id 为 `0x0002`、ack_seq 与当前待确认动作相同，才生成 `ActionAcked`。有效模式和事件都回 `0x0003`，包含原消息 ID 和 seq。每个 ID 独立去重，同 seq 不同值会交付，例如修复前遗漏的 `Auto → Fault`。速度反馈直接解码交付，不回 ACK。 [接收和分发](../src/serial.cpp#L141-L237) |
| 动作重发 | 首发成功后才登记待确认状态。默认 50 ms 未匹配 ACK 时由 `update()` 重发，使用原帧原 seq，最多 3 次。最后一次重发后还会等待一个超时周期，随后清除待确认并排入 `ActionFailed`。实际时刻取决于调用频率。调用方一次只能有一个待确认动作，并负责记录最终失败。 [首发](../src/serial.cpp#L125-L138) · [超时](../src/serial.cpp#L239-L257) |

## 联调风险与边界

- **ACK 处理会被轮询积压延后。** `poll()` 每次最多交付一条消息，处理到一条反馈就返回，后面的模式、事件或 ACK 留到后续调用。持续反馈速率等于消费速率时，事件突发带来的积压很难消化。若 `update()` 先执行，它还能在 ACK 已进入缓冲区时提前重发，积压跨过最后一个超时周期时会先报告 `ActionFailed`。G3 联调应覆盖 30 Hz 反馈与事件突发并发，记录 ACK 从到线到处理的时延。优先及时轮询并消化积压，再驱动重发定时器。 [接收和更新](../src/serial.cpp#L141-L257)
- **SDK 的零超时读取有额外等待。** `read(buf, 256)` 使用 `recv_len=-1, timeout=0`。后端在收空且未填满 256 B 时会短暂休眠，默认波特率下按源码计算约 2.85 ms，随后再查尾字节。应用主循环预算应计入这段耗时。 [读取签名](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/peripheral/include/maix_uart.hpp#L214-L231) · [后端计时](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/peripheral/port/linux_common/maix_uart.cpp#L323-L326) · [读取后端](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/peripheral/port/linux_common/maix_uart.cpp#L503-L547)
- **引脚 API 的成功返回需要上板核实。** SDK 的 A18/A19 分支未传播底层 `set_pinmux()` 的返回值。若 `/dev/mem` 无法打开或映射，仍可记录功能并返回成功，`get_pin_function()` 读取的也是这一记录。首次联调应以物理环回或对端收发确认引脚复用。 [底层访问](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/peripheral/port/maixcam/maix_pinmap.cpp#L233-L269) · [引脚成功返回](https://github.com/sipeed/MaixCDK/blob/83f8b8d456813932526601a40757bdafe452e718/components/peripheral/port/maixcam/maix_pinmap.cpp#L761-L762)
- **CRC 有效但消息值非法时也会回 ACK。** 模式或事件帧在 `decode_frame()` 检验 payload 前就回 ACK。长度正确但枚举值非法时还会更新去重记录。当前按协议发送时两端只发定义内的值，联调遇到这种 ACK 却无应用事件时应优先检查控制板固件的字段取值和协议版本。 [ACK 和去重顺序](../src/serial.cpp#L186-L223)
- **正错误码兼容依赖当前帧长。** 现有完整写入的字节数都与 6 和 14 不同。SDK 写循环如果在部分写入后遇到返回 0，也能返回实际部分长度，该长度恰为 6 或 14 时会被当作失败。扩展消息长度或更换 SDK 时应复核此约束。长期可让 SDK 按头文件返回负错误码，或限制单次请求至多 5 字节以分开字节数与正错误码。 [写入处理](../src/serial.cpp#L24-L49)
- **序号碰撞按 v0.5 已知限制处理。** 同一 cmd_id 的新消息若与最后一次已执行消息的 seq 和 data 都相同，仍会收到 ACK 但不会重新交付。若将来需要从协议上区分，可靠消息可使用会话 ID 加会话内不复用的计数器。重发和 ACK 都携带同一个完整 ID，接收端按 ID 去重。 [v0.5 §5](../../../protocol/Serial-Communication-Protocol-v0.5.md#5-规则)
- **解析器重同步和丢包诊断。** CRC8 失败即时开始搜索下一处 SOF。CRC16 失败也从原 SOF 后重新搜索，因此候选范围内部字节仍可能被视作下一帧的起点。通过 CRC 的未知帧则按完整长度跳过。当前实现保留序号与回绕，但没有对外输出协议 §5 提及的按序号差值统计丢包。 [帧解析](../src/codec.cpp#L137-L203)

## 仓库接入状态

`vision/CMakeLists.txt` 仅接入 pipeline、controller、adapter。串口库的独立 CMake 与笔记本测试已就绪，MaixCDK 应用入口和 `serial_link_test` 待接入。板端验收可沿用采集工具的 SDK 组件及部署方式，并覆盖空设备、115200 8N1 环回、ACK 匹配与重发、重复模式与事件、反馈突发和坏帧恢复。 [视觉总构建](../../CMakeLists.txt) · [联调计划](../tools/README.md) · [MaixCDK 部署示例](../../tools/capture_cpp/README.md)
