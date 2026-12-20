# serial-test

串口通信测试工具。独立 MaixCAM app，只链接 serial 库与速度发送线程，
不带相机、管线和 OpenCV。目录之外的文件不改动。

## 构建

在 `vision/app/tools/serial-test` 目录执行。设置 SDK 路径后打包：

```bash
export MAIXCDK_PATH="$HOME/projects/MaixCDK"
maixcdk release -p maixcam --toolchain-id default
```

安装包在 `dist/` 下，文件名形如 `serial_test_v0.1.0.zip`，
版本号以 `app.yaml` 为准。

## 部署

板子 IP 为 `10.11.226.1`。上传安装包并安装：

```bash
scp dist/serial_test_v0.1.0.zip root@10.11.226.1:/root/
ssh root@10.11.226.1 'app_store_cli install /root/serial_test_v0.1.0.zip'
```

## 运行

SSH 登录板子：

```bash
ssh root@10.11.226.1
```

运行前先结束桌面程序 `launcher_daemon`，否则程序跑起来
没反应。两种杀法任选：

```bash
killall launcher_daemon
```

killall 无返回时 Ctrl+C 打断，改按 PID 杀：

```bash
kill -9 $(pidof launcher_daemon)
ps | grep launcher
```

然后直接运行，命令行参数选测试内容：

```bash
/maixapp/apps/serial_test/serial_test
/maixapp/apps/serial_test/serial_test velocity 0.2 0 0 5
/maixapp/apps/serial_test/serial_test action deliver
```

想留档时用 tee 同时写文件：

```bash
/maixapp/apps/serial_test/serial_test 2>&1 | tee /root/serial-test.log
```

点图标启动目前不可用：启动器会传未知参数，图标启动判断不成立，
会报用法退出、日志为空（推测 stdin 仍是终端，未实测确认）。统一用 SSH 运行，
图标启动以后再修。

## 配置

串口配置用 `serial::SerialConfig` 默认值：`/dev/ttyS1`、115200、
ACK 超时 50 ms、动作最多重发 3 次。要改在 `main.cpp` 里给
结构体字段赋值，不读 YAML。
