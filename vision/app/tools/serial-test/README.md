# serial-test

串口通信测试工具。独立 MaixCAM app，只链接 serial 库与速度发送线程，
不带相机、管线和 OpenCV。目录之外的文件不改动。

## 构建

在 `vision/app/tools/serial-test` 目录执行。先激活已有的 MaixCDK
Python 环境，再设置 SDK 路径：

```bash
export MAIXCDK_PATH="$HOME/projects/MaixCDK"
maixcdk release -p maixcam --toolchain-id default
```

安装包在 `dist/` 下，文件名形如 `serial_test_v0.1.0.zip`，
版本号以 `app.yaml` 为准。

## 部署

板子 IP 为 `10.11.226.1`。先结束板上正在运行的 app_test，
避免两个程序抢串口，再安装：

```bash
scp dist/serial_test_v0.1.0.zip root@10.11.226.1:/root/
ssh root@10.11.226.1 'app_store_cli install /root/serial_test_v0.1.0.zip'
```

## 运行

SSH 登录板子后直接运行，命令行参数选测试内容：

```bash
ssh root@10.11.226.1
/maixapp/apps/serial_test/serial_test
```

## 配置

串口配置用 `serial::SerialConfig` 默认值：`/dev/ttyS1`、115200、
ACK 超时 50 ms、动作最多重发 3 次。要改在 `main.cpp` 里给
结构体字段赋值，不读 YAML。
