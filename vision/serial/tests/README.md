# serial tests

笔记本测试使用 C++17 和 OpenCV core，编译 `crc.cpp`、`codec.cpp`、`config_loader.cpp`。协议算例来自 [v0.5](../../../protocol/Serial-Communication-Protocol-v0.5.md)，线上字节与 v0.4 一致。

| 测试组 | 覆盖范围 |
| --- | --- |
| CRC | 协议附录的空输入、`"123456789"`、§4.1 帧头和整帧 |
| 编解码 | §4.1–4.3 发送帧逐字节比对。覆盖两种动作、ACK 小端字节序、非零 seq、所有合法模式和事件、速度反馈的符号和比例，以及非法长度、枚举和不产出应用消息的 ID |
| 解析器 | §4.1–4.7 的全部线上算例，核对 ID、seq 和 payload。覆盖任意位置分包、逐字节输入、粘包、噪声、坏 CRC8 立即重同步、坏 CRC16 恢复、长度 0 / 64 / 65 / 256、完整跳过未知帧、ACK 解析后重编码，以及 255→0 和重复序号的保留 |
| 配置加载 | 读取实际模板、覆盖全字段、缺字段和无已知字段时留默认、显式零重发。缺文件抛 `std::runtime_error`，消息为 `SERIAL_CONFIG_OPEN_FAILED:<path>`。零字节、纯注释和语法错误在 OpenCV 4.6.0 下抛 `cv::Exception` |

## 运行

```sh
cmake -S vision/serial -B /tmp/serial-test -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/serial-test --target serial_tests --parallel
ctest --test-dir /tmp/serial-test --output-on-failure
```

指定 `serial_tests` 目标即可构建笔记本用的测试。默认构建还会尝试编译依赖 MaixCDK 的 `serial` 库。

测试源文件及夹具由 Codex 编写。去重回 ACK、动作 ACK 匹配与超时重发由板端 `Serial` 执行，联调计划见 [tools](../tools/README.md)。实测结果见 [笔记本测试报告](../docs/test-report.md)。
