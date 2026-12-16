# app tests

`speed_sender_test` 测试 `app::SpeedSender` 的周期发送和线程生命周期。发送函数注入记录假函数，只依赖 C++17 标准库，笔记本上即可运行。

当前只有 `speed_sender_test` 一个目标。状态机等后续组件加入 app 时，在本目录新增各自的测试目标，本文件覆盖表随之扩充。

| 测试组 | 覆盖范围 |
| --- | --- |
| 周期发送 | start 后按周期持续发送，帧数与时长相符，节奏无明显漂移。 |
| 初始零速 | 未 set_velocity 前发送零速度。 |
| 速度更新 | set_velocity 后下一帧起发送新值，旧值不再出现。 |
| 启停幂等 | 重复 start / stop 无副作用；stop 后不再发送，stop 后可再 start。 |
| 析构停线程 | 未 stop 直接销毁对象，线程被停并 join，不挂死不崩溃。 |
| 发送异常 | 发送函数抛异常时线程不退出，下一拍继续发送最新值。 |
| 并发更新 | 主线程高频 set_velocity 时发送值不撕裂，始终是某次写入的完整三元组。 |

## 运行

在项目根目录构建主机测试目标。

```sh
cmake -S vision/app -B /tmp/speed-sender-test -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/speed-sender-test --target speed_sender_test
ctest --test-dir /tmp/speed-sender-test --output-on-failure
```

测试实现待补，由 codex 补全/扩充具体测试内容及检查。
