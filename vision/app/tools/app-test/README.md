# 板端视觉 App 的 MARK / TAG 跟随测试

相机 → 管线 → 适配 → 控制 → 串口 → 显示。

## 作用

板端视觉 App 固定以 `FOLLOW` 模式验证板上帧率、延迟、串口收发和跟随输出。跟随工具直接调用控制器。[正式主程序](../../README.md#正式主程序)已接入[动作库](../../README.md#动作库)，负责比赛中的目标选择、跟随退出与恢复。

## 链路

相机每帧读同帧 VPSS 双灰度图。Pipeline 输出位姿和 G4 轨迹，应用按下面的优先级选目标。Adapter 转到车体系并组装 `CurrentState` / `DesiredState`，Controller 算出速度，经应用层平移保护后交给速度发送线程，以约 30 Hz 定拍以 `0x0001` 发给控制板。Display 通过硬件缩放显示原生 NV21，并叠加文字和框。

每帧先排空串口消息队列。`0x0011` 更新 Manual / Auto / Fault，串口库自动回 `0x0003` ACK。本帧收到 `0x0014` 时使用最新一条自车速度反馈，否则使用上帧交给发送线程的指令。`0x0002`、`0x0012`、`0x0013` 留到投放联调。连续读帧失败时跳过该轮，达到 30 次后退出。

## 目标选择

1. **优先跟 MARK。** 只要 G4 轨迹的最近一次位置量测距本帧不超过 500 ms，就用 G4 的位置和可选速度。短时丢检仍用 `COAST` 预测。航向取本帧可用的 MARK 位姿，期望位置取 `adapter.yaml` 的 `follow_target_position`。
2. **MARK 未建轨或量测超过 500 ms 时，尝试跟 TAG。** 按管线输出顺序取第一个有米制位姿的 AprilTag，用它的位置和航向，期望位置取 `approach_target_position`。TAG 的平移走位置环，目标速度前馈为零。两种目标共用 `follow_target_heading`。
3. **TAG 丢失时短暂保持位置。** 距上次选中 TAG 位姿不超过 500 ms 时，沿用其相机系位置。本帧缺少 TAG 位姿时按控制器的航向缺测逻辑处理。MARK 一旦重新获得 G4 位置量测，当帧恢复优先。

## 平移保护

Auto 下，有符合上述条件的 MARK 或 TAG 才发送控制器的平移指令，否则发零平移。角速度继续取控制器输出。启动默认 Manual，Manual 和 Fault 均发全零。两处 500 ms 都以相机帧的单调时戳计算，等于 500 ms 的帧仍可用。门槛写在测试入口中。读帧失败时置零速。 [MARK 实地回放](../../../docs/performance/implementation/follow-translation-freshness.md) · [协议 v0.5](../../../../protocol/Serial-Communication-Protocol-v0.5.md#5-规则)

## 屏显

`FOLLOW` 是固定的适配模式。`cmd` 显示交给发送线程的最终指令，`act` 在本帧收到反馈时显示。MARK 路径显示检测框、G4 的 `MEASURED` / `COAST` 与可用的位置、速度。TAG 路径显示当前目标位置，只有本帧位姿有效时才画对应的 TAG 框。仅沿用上次位置时，框和跟踪态留空。显示库把原图坐标的框映射到屏幕。屏显 Hz 取相邻两次成功读帧间隔的倒数，做指数平滑后取整。

## 构建

视觉顶层构建保留 `app_test` 目标。部署工程打包[正式程序](../../README.md#板端部署配置)。跟随工具的入口、配置、打包清单和安装包都在本目录。首次上板先按[首装与构建](../../../docs/maixcam-app-first-build.md)准备各库配置，再补下文的[检测开关](#运行)。

已有板端配置时，可在本目录独立打包。按首装指南准备 MaixCDK 和部署仓的 AprilTag，进入同一 Python 环境。以下命令从比赛仓库根目录开始。

```bash
export MAIXCDK_PATH="$HOME/projects/MaixCDK"
export PNX_DEPLOY_DIR="$HOME/projects/pnx-maixcam-app"
cd vision/app/tools/app-test
maixcdk release -p maixcam --toolchain-id default
```

安装包在本目录 `dist/` 下，沿用原应用 ID，安装时更新同 ID 的跟随工具。发布新版前单独递增本目录[打包清单](app.yaml)的版本。独立包带运行库和 OpenCV 许可，直接使用板上已有的 `/root/config`，不含配置模板。按[安装步骤](../../../docs/maixcam-app-update.md#2-打包并安装)选择本目录的 ZIP。两应用可共存，切换前先退出占用相机和串口的应用。

### 历史安装包

- `dist/` 外层保留独立打包的 0.1.14。原部署仓的 0.1.0 至 0.1.14 共 15 个 ZIP、发布记录和解包目录全部移到 `dist/archive/`。两份 `app_test_v0.1.14.zip` 同名，归档版随包带配置。
- 回退时直接按目录和版本选 ZIP。归档发布记录保留打包时的旧路径，校验用其中的 `sha256sum`。如需恢复旧配置，先备份板上现值，再从对应版本的 ZIP 取用。整个 `dist/` 只在本机保存。

## 运行

板上启动时从 `/root/config` 读取各库配置及 `app-test.yaml`，标准错误和[调试数据](#导出调试数据)追加到 `/root/app_test.log`。`app-test.yaml` 必须存在，省略任一开关键时该路默认开启。应用启动时读取一次，修改后重启。 [开关配置示例](config/app-test.yaml)

在 `/root/config/controller.yaml` 的 `position` 下，`gain_x`、`gain_y` 分别设置纵横向位置 P 增益，默认均为 3.0。`feedforward_gain_x`、`feedforward_gain_y` 分别设置纵横向速度前馈系数，默认均为 1.0。排查静止 MARK 跟随晃动时，可先只把晃动方向的前馈系数改为 0.0，重启后在相同条件下对照。TAG 没有表观速度，调前馈系数不会改变 TAG 跟随。[配置迁移与验证](../../../docs/controller-position-gains-report.md)

首次配置或从没有检测开关的版本升级时，确认板上已有各库配置且缺少 `app-test.yaml`。在电脑上的本目录执行下列命令，地址换成板子 IP。已有此文件时按需调整开关即可。

```bash
scp config/app-test.yaml root@192.168.1.50:/root/config/
```

| `mark_enabled` | `tag_enabled` | 跟随目标 |
| ---: | ---: | --- |
| `1` | `1` | MARK 优先，超时后由可用的 TAG 接管 |
| `1` | `0` | 仅 MARK |
| `0` | `1` | 仅 TAG |
| `0` | `0` | 无跟随目标，Auto 下平移为零 |

MARK 跟随要求 `tracking.yaml` 的 G4 `source` 使用 `MARK`，并配置跟踪 profile。TAG 跟随要求在 `pose.yaml` 的 `tag.allowed_ids` 加入实物 ID，并在 `tag.sizes` 为对应 ID 设置 `side_m`（米，按标记黑色边框的外边长填写）。默认白名单为空，默认开关配置下只运行 MARK 跟随。只有像素角点的 TAG 不参与跟随。 [位姿配置示例](../../../pipeline/config/pose.yaml)

## 导出调试数据

每次启动在同一文件中追加一段。结束本轮跟随后，在**电脑端 Linux 或 WSL 终端**执行下列命令，把 IP 换成板子的实际地址。第一条取回完整日志，第二条仅显示各次启动参数和逐帧数据。

```bash
scp root@192.168.1.50:/root/app_test.log ./follow.log
grep -E '^(START|DATA),' follow.log
```

只看最后一次启动的记录时，在电脑端执行以下命令。需要单独保存时，在末尾加 `> latest.log`。

```bash
grep -E '^(START|DATA),' follow.log | tac | sed '/^START,/q' | tac
```

主机回放示例中，第二帧缺少反馈。

```text
START,1797991719,gain_x=1.5,gain_y=2.5,ff_x=0,ff_y=0,heading_gain=1,yaw_alpha=0.25
DATA,1447867105,0.375000,-0.250000,0.150000,-0.120000,0.340000,-0.056000,1
DATA,1447867111,0.375000,-0.250000,0.150000,nan,nan,nan,1
```

- `START` 后依次是板端启动时间（Unix 秒）、纵横向位置增益、纵横向前馈系数、航向 P 增益和航向滤波系数。`ff_x`、`ff_y` 对应 `feedforward_gain_x`、`feedforward_gain_y`。从 0.1.14 起，末尾的 `heading_gain`、`yaw_alpha` 分别取自 `heading.gain` 和 `yaw_filter.alpha`。
- `DATA` 后依次是 `t_us,cmd_vx,cmd_vy,cmd_omega,feedback_vx,feedback_vy,feedback_omega,mode`。线速度用 m/s，角速度用 rad/s。`mode` 取串口模式，0 手动、1 自动、2 故障。
- `t_us` 在本帧最终指令交给发送线程后立即读取，使用单调时钟。段内相邻时戳相减得到指令更新间隔。串口实际发送和反馈采样各有自己的时刻。
- 同一轮收到多条反馈时只记最后一条。缺反馈写 `nan,nan,nan`，实测停车写零。读帧失败只记错误，跳过该帧的 `DATA`。

日志持续追加，定期导出并留意板端剩余空间。[修改与验证报告](../../docs/follow-log-report.md)

### 导出 PNG

在电脑端用 Python 3 和 Matplotlib 运行[绘图脚本](scripts/plot_follow.py)。从仓库根目录执行，替换板端 IP。以下命令直接读取板上日志，将最近一次启动的曲线保存为当前目录的 `follow.png`。

```bash
plot=vision/app/tools/app-test/scripts/plot_follow.py
ssh root@192.168.1.50 'cat /root/app_test.log' | python3 "$plot" -
```

已有本地 `follow.log` 时，先列出每段的编号和参数。省略 `--run` 画最后一次，指定 `--run 1` 画第一次。`-o` 指定图片路径。

```bash
plot=vision/app/tools/app-test/scripts/plot_follow.py
grep '^START,' follow.log | nl -ba
python3 "$plot" follow.log
python3 "$plot" follow.log --run 1 -o run-1.png
python3 "$plot" follow.log --run 1 --auto -o run-1-auto.png
```

加 `--auto` 只画所选启动段中 `mode=1` 的 `DATA` 行。省略 `--run` 仍选最后一次启动。选中段没有自动帧时提示段号并退出。

横轴默认从本次启动的首帧起算。加 `--auto` 后改用 Auto 累计时间（秒），保留每段内部的实际帧间隔。再次进入 Auto 时，首帧接在上一段末帧的同一时刻，段间不留空白，指令、反馈和模式曲线均在拼接处断开。

图标题分两行显示启动编号与时间、该段实际记录的参数。旧日志仍显示原四项。图中从上到下为 vx、vy、ω 的指令与反馈对比，以及串口模式。反馈缺测处断线。若系统安装的 Matplotlib 和用户目录的 NumPy 版本不兼容，可将上述 `python3` 换成 `python3 -s`，使用系统配套的两个包。

## 文件

- `src/main.cpp` 组装相机、视觉管线、控制、串口和显示，并选择跟随目标。
- `include/config.hpp` 和 `include/config_loader.hpp` 声明开关配置及加载接口。`src/config_loader.cpp` 用 OpenCV `FileStorage` 读取 `config/app-test.yaml` 的键，板上从 `/root/config` 加载同名文件。
- [CMakeLists.txt](CMakeLists.txt) 保留视觉顶层构建，独立打包时复用部署仓的 OpenCV 组件和 SDK 兼容头。[主组件](main/CMakeLists.txt)编译跟随入口、配置加载器、速度发送线程及各库，链接部署仓的 AprilTag。
- [检测开关修订和验证报告](docs/detection-switches-report.md)
- [自动模式绘图验证报告](docs/plot-follow-auto-report.md)

绘图：--auto 只画 Auto 段并拼接（段间留 0.5s 空白）；-o 输出 .pdf 为矢量图，放大不糊；曲线纯连线、细线宽。
