# serial tests

笔记本测试使用 C++17、线程库和 OpenCV core。各测试共用 `crc.cpp`、`codec.cpp`、`config_loader.cpp`，并发和动作测试额外编译 `serial.cpp`。协议算例来自 [v0.5](../../../protocol/Serial-Communication-Protocol-v0.5.md)，线上字节与 v0.4 一致。

| 测试组 | 覆盖范围 |
| --- | --- |
| CRC | 协议附录的空输入、`"123456789"`、§4.1 帧头和整帧 |
| 编解码 | §4.1–4.3 发送帧逐字节比对。覆盖两种动作、ACK 小端字节序、非零 seq、所有合法模式和事件、速度反馈的符号和比例，以及非法长度、枚举和不产出应用消息的 ID |
| 解析器 | §4.1–4.7 的全部线上算例，核对 ID、seq 和 payload。覆盖任意位置分包、逐字节输入、粘包、噪声、坏 CRC8 立即重同步、坏 CRC16 恢复、长度 0 / 64 / 65 / 256、完整跳过未知帧、ACK 解析后重编码，以及 255→0 和重复序号的保留 |
| 配置加载 | 读取实际模板、覆盖全字段、缺字段和无已知字段时留默认、显式零重发。缺文件抛 `std::runtime_error`，消息为 `SERIAL_CONFIG_OPEN_FAILED:<path>`。零字节、纯注释和语法错误在 OpenCV 4.6.0 下抛 `cv::Exception` |
| 并发调用 | 两个线程共用一个 `Serial`，各发 512 帧速度，其中一个线程还调用 `send_action()`、`poll()`、`update()`。检查写入互斥、发送序号回绕、自动 ACK、原帧重发和单次失败交付 |
| 动作取消 | 首次重发前后取消、空闲和重复取消、迟到 ACK、下一次投放的序号与重发、正常确认。核对取消保留已排队的失败、接收缓存、模式和事件去重及自动 ACK |

## 运行

```sh
cmake -S vision/serial -B /tmp/serial-test -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/serial-test --target serial_tests --parallel
ctest --test-dir /tmp/serial-test --output-on-failure
```

指定 `serial_tests` 目标即可构建笔记本用的测试。默认构建还会尝试编译依赖 MaixCDK 的 `serial` 库。

测试源文件及夹具由 Codex 编写。并发和动作测试使用[模拟接口](fake_maix/)，将超时设为 0、最多重发一次，用两次 `update()` 触发重发和失败。真实 UART 时延、动作 ACK 匹配与去重仍需[板端联调](../tools/README.md)。实测结果见[笔记本测试报告](../docs/test-report.md)和[动作取消报告](../docs/action-cancel-report.md)。
