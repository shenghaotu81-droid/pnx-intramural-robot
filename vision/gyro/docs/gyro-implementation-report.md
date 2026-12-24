# 板载陀螺接入与 1.0.2 打包报告

2026-12-24。正式程序将板载 QMI8658 的校准后角速度用于定位积分、控制器自车转动补偿及方位预测。每帧三处共用一个值。平移速度仍取本轮电控反馈或上一帧有效命令。 [库接口](../README.md) · [正式入口](../../app/main.cpp)

## 驱动与回退

- MaixCAM-Pro 的板载 QMI8658 接在 I2C4，地址 0x6B。器件初始化按手册只开启陀螺，配置 250 Hz、±256 °/s，16 位原始值按 128 LSB/(°/s) 换算。校准前等待 200 ms，默认按 5 ms 间隔取 200 个静止样本的均值。 [Sipeed 板载说明](https://wiki.sipeed.com/maixpy/doc/en/ext_dev/qmi8658.html) · [QMI8658C 数据手册](https://www.qstcorp.com/upload/pdf/202210/13-52-27%20QMI8658C%20Datasheet%20Rev%20A%20%281%29.pdf)
- 部署 SDK `83f8b8d4` 的上层驱动在 I2C 读失败返回空指针时会继续解引用。库直接用 MaixCDK I2C 读写 QMI8658，保留公开接口。总线失败返回空，主循环当帧回退。 [固定版本上层实现](https://github.com/sipeed/MaixCDK/blob/83f8b8d4/components/ext_devs/ext_dev/src/qmi8658/ALICHOUCHENE_Qmi8658c/qmi8658c.cpp#L229)
- 启动时先持续发零速，再校准一次。打开配置、初始化或校准失败时在 `/root/app.log` 记录 `GYRO_UNAVAILABLE`，本次运行使用后两层。运行时每个有效 Auto 帧依次取陀螺读数、本轮最终电控反馈和上一帧有效命令，最后一级过期取零。第二次轮询处理模式变化后才使用读数，换轮丢弃当前帧并保留启动零偏。

## 验证

| 项目 | 结果 |
| --- | --- |
| 陀螺主机测试 | 使用模拟 MaixCDK I2C 测真实加载和读取代码。覆盖默认配置、覆盖值与缺项、非法轴与缺文件、寄存器顺序、三轴选择、符号、零偏、单位、零值、失败和次帧恢复 |
| 正式入口回放 | 保留实际主循环、发送线程、动作库及视觉管线，模拟相机、串口和 I2C。两组共 16 帧，核对陀螺零值优先、反馈回退、命令回退、过期取零、故障恢复、切 Manual 与再进 Auto。初始化失败组只用后两层 |
| 既有主机回归 | app 4、管线 13、控制器 9、串口 6、适配 2、定位 1、相机 1、显示 1，合计 37 项全部通过 |
| 板端构建 | 用 MaixCDK Release 构建并链接 RISC-V musl 正式入口。部署仓编入 gyro 两个源文件并链接 SDK peripheral |

## 安装包

部署仓 `dist/pnx_vision_v1.0.2.zip` 已生成，8,935,330 字节。应用 ID 为 `pnx_vision`，中文名为 PNX 视觉。核对 ZIP 完整性及 SHA-256，内有正式入口、12 份配置、44 个运行库文件和 7 份许可。包内 `gyro.yaml` 与两仓模板一致。保留 0.1.0 安装包，构建产物沿用原目录和 Git 忽略规则。

```text
ae7b508bbaf88e89a06a702a4b66899f50231a369cea531174617968eb1ea594
```

上板时将包内 `gyro.yaml` 合入 `/root/config`，保持静止启动。实物核对芯片轴、左转符号、定角转动的积分结果和急停后的噪声。当前验证覆盖软件路径和安装包，实车精度待测。 [升级步骤](../../docs/maixcam-app-update.md) · [联调条件](../../docs/maixcam-app-next-steps.md)
