# serial tests

串口库本身（`Serial` 类，MaixCDK UART）只编给板子用（交叉编译），笔记本上只测纯的部分：CRC、表驱动编解码、帧解析、配置加载。只编 `crc.cpp`、`codec.cpp`、`config_loader.cpp`，不编 `serial.cpp`（MaixCDK，编给板子用的部分），所以测试能在笔记本上跑，不需要板子。

| 测试组 | 覆盖范围 |
| --- | --- |
| CRC | 协议附录的测试向量：空输入、`"123456789"`、§4.1 算例帧头与整帧 |
| 编解码 | §4 七个算例（4.1–4.7）逐字节核对；解码再编码 round-trip 还原 |
| 解析器 | 坏 CRC 丢帧并回到等 SOF；`data_length > 64` 丢帧；未知 cmd_id 按 `data_length` 跳过；seq 回绕 255→0；重复 seq 去重（不重复执行，但照常回 ACK） |
| 配置加载 | 全字段、缺字段留默认、空文件、缺文件抛 `SERIAL_CONFIG_OPEN_FAILED:<path>` |

## 运行

```sh
cmake -S vision/serial -B /tmp/serial-test -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/serial-test
ctest --test-dir /tmp/serial-test --output-on-failure
```

测试源文件及夹具由 Codex 编写。板端链路测试见 tools/（联调时再定）。
