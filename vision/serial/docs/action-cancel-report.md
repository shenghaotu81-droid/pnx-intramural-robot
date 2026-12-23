# 串口库待确认动作取消报告

[Serial](../include/serial/serial.hpp) 增加 `void cancel_pending_action()`。切出 Auto、收到 `CannotDeliver` 或 `Delivered` 时，主程序可在本轮 `update()` 前停止投放重发。调用顺序见[主程序设计](../../app/docs/main-design.md#取消待确认动作)。

## 改动

- [实现](../src/serial.cpp)沿用同一把互斥锁，只清 `has_pending_action_`。`poll()` 匹配 ACK 和 `update()` 重发都检查这个标志。下次首发成功后照常记录新帧、序号和时间，重发次数归零。
- 无待确认动作时无操作。取消不写 UART、不占序号、不产生动作结果，保留接收缓存、去重记录和已排队的消息。未调用取消时收发行为不变。
- 取消只在本地生效。若 `update()` 已先取得锁并重发，该帧无法撤回。迟到的 ACK 仍按动作 ID 和序号匹配，8 位序号回绕后无法区分同 ID、同序号的旧 ACK。[协议 v0.5](../../../protocol/Serial-Communication-Protocol-v0.5.md#5-规则)和串口配置不变。

## 回归

[动作测试](../tests/action_test.cpp)使用模拟 UART，超时设为 0，最多重发一次。逐帧比对写出的字节和 `poll()` 交付的消息。

| 场景 | 结果 |
| --- | --- |
| 空闲取消，投放重发一次后连续取消两次，再发投放 | 旧动作不报失败。旧 ACK 在空闲和等新 ACK 时均被丢弃。新动作按下一序号首发、原帧重发，匹配后只交付一次确认 |
| 首次重发前取消，接收缓存中还有重复模式、重复事件和速度反馈 | 动作只发一次，模式和事件重复帧仍回 ACK，应用只收到各一次模式和事件，反馈正常交付 |
| 动作失败已入队，轮询前取消 | 原 `ActionFailed` 仍交付一次 |

- 串口库 Release 和 Debug 均开启 `-Wall -Wextra -Wpedantic -Werror`，CTest 均为 **6/6 通过**，共 26 组。Release 下动作和并发测试各连续运行 100 次通过。动作测试另用 AddressSanitizer 和 UndefinedBehaviorSanitizer 运行通过。[复测命令](../tests/README.md#运行)
- 在仓库外分别让取消失效、清空消息队列、清空解析缓存、忽略 ACK 序号、重置发送序号。五个对照程序均由动作测试检出。
- app 独立 Release 测试 **3/3 通过**。用部署工程和串口通信工具各自的 MaixCAM 编译参数重编串口及入口，复用已有依赖链接两个 RISC-V 可执行文件，均核对到新接口符号。两处直接编译串口源码，无需改构建清单或部署仓。

本次未打包或上板。正式主程序接入时还需按[联调计划](../tools/README.md)核对真实 UART 时序，并与电控确认新序号重复投放的处理。
