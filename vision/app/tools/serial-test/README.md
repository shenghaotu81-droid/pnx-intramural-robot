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

​```bash
/maixapp/apps/serial_test/serial_test 2>&1 | tee /root/serial-test.log
​```

直接点图标启动等于无参数运行：只监听，收到模式和事件正常回 ACK，
但不发送速度和动作，打印写入 `/root/serial-test.log`。测内容对不对用 SSH，测通不通点开也行。
注意点开后占着串口，SSH 测试前先关掉它。

## 配置

串口配置用 `serial::SerialConfig` 默认值：`/dev/ttyS1`、115200、
ACK 超时 50 ms、动作最多重发 3 次。要改在 `main.cpp` 里给
结构体字段赋值，不读 YAML。
