# 板端视觉 App 的 MARK 跟随入口

跟 MARK 测试程序：相机 → 管线 → 适配 → 控制 → 串口，全链路验证（含显示）。

## 作用

当前入口只跟 MARK，供板上验证帧率、延迟、串口收发和跟随输出。正式 G3 可复用这些库的调用顺序，并接管 FOLLOW 的退出与恢复策略。

## 链路

相机每帧读 VPSS 双灰度，pipeline 处理后由 adapter 转车体系并组装 CurrentState/DesiredState。controller 算出速度，经应用层平移保护后用串口 0x0001 发给控制板。display 通过硬件缩放显示原生 NV21，并叠加屏幕像素坐标下的文字和框。

串口走通 4 条消息：0x0001 速度指令、0x0014 速度反馈、0x0011 模式、0x0003 ACK。投放相关的 0x0002、0x0012、0x0013 不在这里测，等做到投放那步再测。

## 平移保护

Auto 下，有轨迹且最近一次 G4 位置量测在 500 ms 内时，发送控制器的平移指令。超过 500 ms 或无轨迹时发送零平移，有新位置量测时恢复。角速度仍取控制器输出，Manual 和 Fault 发全零。屏幕的 `cmd` 显示实际发送值。500 ms 是测试入口的临时门槛，沿用原板端配置。 [实地回放与板测步骤](../../../docs/performance/implementation/follow-translation-freshness.md)

## 构建

正式应用用 MaixCAM 工具链交叉编译。

## 运行

板上启动时从 `/root/config` 读取各库配置。

## 文件

- `main.cpp`：组装相机、视觉管线、控制、串口和显示。
- `CMakeLists.txt`：构建此入口。板上安装名称由部署工程的 `app.yaml` 决定。
