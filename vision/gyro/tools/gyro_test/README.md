# gyro_test

MaixCAM-Pro 独立陀螺测试。屏幕显示校准后的角速度（rad/s）与从零起算的累计角度（rad）。俯视逆时针为正，累计角度可跨越多圈。 [陀螺库](../../README.md)

## 构建

在本目录执行。复用正式部署仓的 OpenCV 组件。

```bash
export MAIXCDK_PATH="$HOME/projects/MaixCDK"
export PNX_DEPLOY_DIR="$HOME/projects/pnx-maixcam-app"
maixcdk release -p maixcam --toolchain-id default
```

安装包在 `dist/gyro_test_v0.1.1.zip`，版本以 [app.yaml](app.yaml) 为准。

## 部署与运行

退出板上正在用陀螺仪或屏幕的程序，再上传并安装。将示例 IP 替换为板子的实际地址。

```bash
scp dist/gyro_test_v0.1.1.zip root@10.11.226.1:/root/
ssh root@10.11.226.1 'app_store_cli install /root/gyro_test_v0.1.1.zip'
```

从应用列表打开「陀螺测试」，也可在板上终端运行 `/maixapp/apps/gyro_test/gyro_test`，终端用 Ctrl+C 退出。界面显示 `Calibrating` 时保持车体静止，数值出现后再转动。每次重新启动都会重新校准，累计角度从零开始。

工具优先读取 `/root/config/gyro.yaml`，与正式程序共用轴、符号和角速度比例 `scale`。文件不存在时使用安装包内的模板。读取失败时界面显示 `read failed`，角度保持在最后一次有效积分值，恢复后从连续有效样本重新积分。 [配置参数](../../README.md#配置-gyroyaml) · [按已知转角标定比例](../../README.md#比例标定) · [实施报告](docs/gyro-test-report.md)
