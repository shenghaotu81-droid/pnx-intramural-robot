# app tests

速度发送线程使用真实的 `app::SpeedSender`，向构造函数传入记录回调。测试只记录发送线程交给回调的速度、时刻和线程 ID，无需串口、相机或 MaixCDK。状态机等组件加入时，在本目录增加各自的测试目标。

## 覆盖范围

`speed_sender_test` 使用 C++17 标准库和系统线程，共 9 组。跨线程等待使用条件变量或通知，超时会报错。测试在调用方线程核对结果，避免检查失败抛出的异常被发送线程捕获。

| 测试组 | 检查内容 |
| --- | --- |
| 默认周期与初始零速 | 启动前无发送，启动后连续发送零速，核对 8 个默认间隔和发送线程 ID |
| 自定义周期 | 25 ms 周期内每次回调耗时 12 ms，核对 10 个间隔，检查回调耗时有没有逐拍累积 |
| 更新与落后恢复 | 启动前预设速度，首帧回调阻塞期间连续更新两次。检查锁外发送、首帧副本不变、恢复后只取最新值、跳过积压节拍 |
| 启停幂等 | 运行中多次启动、重复停止、停止后无回调、重启沿用上次速度 |
| 首帧 | 用较长的测试周期区分启动即发送和等待整拍再发送 |
| 显式停止 | 回调执行期间调用 `stop()`，返回时回调已完成 |
| 析构回收 | 不显式停止，直接离开作用域。析构返回时回调已完成，此后不继续发送 |
| 发送异常 | 连续抛出标准异常和非标准异常，按节拍继续取最新值并恢复发送 |
| 并发更新 | 主线程写 16 万组三元组，逐帧检查字段一致、顺序不回退、观测到中间变化和最后一次写入 |

`speed_sender_start_test` 在 Linux 主机原生构建时额外启用，使用系统的 pthread 和动态链接接口。仅在该测试进程中控制前两次线程创建的结果，成功路径转交真实的 `pthread_create`。覆盖首次返回 `EAGAIN` 后成功、首次返回 `EPERM` 后成功、连续返回两种不同错误后重新启动，共 3 组。检查固定 50 ms 等待、尝试次数、最终异常和失败后的运行状态。

## 运行

独立构建 `app` 需要 C++17、OpenCV 和线程库。在仓库根目录执行以下命令。默认开启 `BUILD_TESTING`，构建全部测试目标后再运行 CTest。

```sh
cmake -S vision/app -B /tmp/speed-sender-test -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/speed-sender-test --parallel
ctest --test-dir /tmp/speed-sender-test --output-on-failure
```

用 `ctest --test-dir /tmp/speed-sender-test -V` 查看各组结果和计时。用 `ctest --test-dir /tmp/speed-sender-test --repeat until-fail:20 --output-on-failure` 检查重复运行的稳定性。常规测试和启动故障测试的 CTest 超时分别为 20 s 和 10 s。

计时采用单调时钟并给调度留出余量。若计时失败，可结合主机负载和输出的间隔复查。[各项判据和实测结果](../docs/speed-sender-test-report.md)
