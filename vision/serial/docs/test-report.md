# serial 笔记本测试报告

独立 Release 和 Debug 构建的 CTest 均为 **6/6 通过**，六个测试程序共运行 **26 组检查**。环境为 x86_64 Linux、GNU C++ 13.3.0、CMake 3.28.3 和 OpenCV 4.6.0。各项测试共用 `crc.cpp`、`codec.cpp`、`config_loader.cpp`，并发和动作测试还用模拟 MaixCDK 接口编译 `serial.cpp`。

## 覆盖与结果

| CTest 项 | 组数 | 实测覆盖 |
| --- | ---: | --- |
| `serial_crc_test` | 3 | 附录的空输入、`123456789`，以及 §4.1 CRC8 `0x78`、CRC16 `0xB827` |
| `serial_codec_test` | 6 | §4.1–4.3 整帧逐字节一致。补测负速度和角速度、两种动作、ACK 的高字节与独立序号、全部有效枚举、有符号 int16 边界、非法 payload、不产出应用消息的 cmd_id |
| `serial_parser_test` | 8 | §4.1–4.7 的 ID、seq 和 payload，噪声后粘包、在各个位置切分短帧、逐字节输入、ACK 解析后重编码、坏 CRC8 和 CRC16 后恢复、长度上限和越界、未知帧内嵌 SOF、重复及回绕序号 |
| `serial_config_load_test` | 5 | 直接加载仓库模板，全字段覆盖，缺字段默认，显式零重发，未知键，缺文件精确错误消息，以及三类无法解析的文件 |
| `serial_concurrency_test` | 1 | 两线程共发 1024 帧速度，另有模式 ACK、动作首发和一次原帧重发。检查写入互斥、共用序号及回绕、模式交付和一次 `ActionFailed`。连续运行 100 次均通过 |
| `serial_action_test` | 3 | 取消停止重发，迟到 ACK 不确认不同序号的新动作，保留接收缓存、去重和已排队的失败。连续运行 100 次均通过。[动作取消报告](action-cancel-report.md) |

完整帧算例直接取自协议。补充的发送帧和帧头向量用协议附录的参考算法独立生成。未知帧测试用 64 字节 payload 包住一条 CRC 有效的模式帧，以验证解析器整帧跳过未知 ID。 [协议 v0.5](../../../protocol/Serial-Communication-Protocol-v0.5.md)

## 回归与观察

- **坏帧头恢复。** 仅输入 5 字节的坏帧头和 10 字节的正常 `Fault` 帧。当前解析器立即返回 `Fault`。单独让同一测试程序链接 `cc72b41` 的 `codec.cpp` 时，该组按预期失败，旧解析器仍在等坏帧头所声明的 73 字节。
- **配置模板。** 修复前，实际加载器读模板时由 OpenCV 抛出 `Input file is invalid`。补上 `%YAML:1.0` 和 `---` 后，模板读取结果为 `("/dev/ttyS1", 115200, 50, 3)`，四个原值全部保留。
- **空文件和缺文件。** 带文件头且无已识别字段的配置返回全部默认值。零字节、纯注释和非法 YAML 三种文件在 OpenCV 4.6.0 下抛出 `cv::Exception`。缺路径的测试验证 `std::runtime_error` 的完整消息为 `SERIAL_CONFIG_OPEN_FAILED:config/missing.yaml`。

```sh
cmake -S vision/serial -B /tmp/serial-test -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/serial-test --target serial_tests --parallel
ctest --test-dir /tmp/serial-test --output-on-failure
```

并发和动作测试检查模拟 UART 记录的帧和 `poll()` 结果。实际串口时延、反馈突发下的 ACK 处理和重发时序需在板端验证。 [板端源码审核报告](serial-review.md) · [联调计划](../tools/README.md)
