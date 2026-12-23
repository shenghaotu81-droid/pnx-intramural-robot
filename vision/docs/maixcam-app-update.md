# MaixCAM App 版本更新

适用于已完成首装的环境。以下电脑命令默认在 **`~/projects/pnx-maixcam-app`** 执行，直接使用现有 SDK、Python 环境、`deps/` 和已调好的 `config/`。

已有板端配置时也可[独立打包跟随工具](../app/tools/app-test/README.md#构建)。独立包沿用原应用 ID，不含配置模板。部署工程仍用跟随入口，待[正式主程序](../app/docs/main-design.md#文件与构建)可上板时再切换入口和同步主程序配置。

## 1. 保存源码和准备本版配置

在比赛仓库保存要部署的代码。板端工程通过 `PNX_VISION_DIR` 读取当前工作区，已保存的本地修改也会编进包里。

- **改已有 `.cpp` 或 `.hpp`**，直接打包。新增 `.cpp` 落在 `main/CMakeLists.txt` 已扫描的目录时会自动纳入。换入口、新增其他目录或接入新的库时，更新该 CMake 文件里的源码、头文件路径或链接依赖。
- **新增或修改 YAML**，把对应文件放到部署仓库的 `config/`，打包时会带上整个目录。例如 `cp ../pnx-intramural-robot/vision/pipeline/config/detector.yaml config/`。只改代码时直接沿用现有配置，保留实机标定和已调好的参数。
- **更新到双灰度 Pipeline 时**，可在已调好的 `detector.yaml` 里删掉 `preprocess.work_width/work_height`，在 `corner` 下写入 `roi_margin_px: 48`。保留板端使用的两级白阈、epsilon 和安装映射。具体配置迁移见 [离线验证报告](performance/implementation/pipeline-grayscale-roi.md)。
- **启用 VPSS 双灰度的版本**，将新版 `camera.yaml` 合入部署仓库及板上的 `/root/config`。新增 `work_width: 832`、`work_height: 624`，删掉旧的 `format: "BGR888"`。保留实机标定和已有检测参数作为首轮对照，板测后单独记录 NV21 的白阈。 [板测验收项](performance/implementation/maixcam-pro-vpss-vo.md)
- **更新 MARK 粗检时**，用现有部署仓库重新打包，沿用板上调好的 `detector.yaml`。透视归一和四片局部成框的板端配置回放使用粗白阈 232、原图白阈 175、候选凸包简化基准 4.5。 [透视归一实施](performance/implementation/pipeline-mark-robustness.md) · [板外亮片排除实施](performance/implementation/pipeline-mark-clutter.md)
- **更新短 M 精修时**，重新打包并沿用板上已调好的 `detector.yaml`。短 M 重选和外推限制使用现有 epsilon，按实际双图比例换算到原图。 [短 M 精修实施与验收](performance/implementation/pipeline-mark-short-corner.md)
- **更新空读与工作轮廓转存时**，直接重新打包，沿用板上的 YAML 和现有 SDK。 [第五轮第一步实施](performance/implementation/maixcam-pro-poll-contour-move.md)
- **更新到 OpenCV 4.10 RVV 时**，更新部署仓后按下方原命令打包。编译时自动使用随仓提供的头文件和库，安装包带齐八个 `.so.410`，沿用板上的 `/root/config`。保留上一版 ZIP 以便回退。 [换库验证](performance/implementation/maixcam-pro-opencv-rvv-deployment.md) · [回退步骤](#4-回退)
- **更新候选积分图排名时**，用含这项改动的视觉源码递增版本并重新打包，沿用当前的部署依赖和 YAML。 [排名实施](performance/implementation/maixcam-pro-layout-rank-integral.md)
- **更新到航向有界重捕时**，可沿用板上的 `controller.yaml`，缺少 `yaw_filter.reacquire_spread_rad` 时使用默认的 `0.05`。需要调整一致性阈值时，在现有配置的 `yaw_filter` 下写入该字段并同步到板上。 [航向实施与验收](performance/implementation/controller-yaw-reacquisition.md)
- **更新 FOLLOW 平移保护时**，重新打包并沿用板端配置。室内可先测稳定检出和无 MARK 的帧率，连接 C 板后再用 MARK 单目标配置验遮挡、平移归零与重检恢复。 [板测步骤](performance/implementation/follow-translation-freshness.md#下一轮板测)
- **更新到带检测开关的版本时**，使用包含新入口与检测配置加载器的部署工程。在打包前加入应用检测配置，安装后将该文件同步到 `/root/config`。两个开关分别以 `1` 启用、`0` 关闭，重启后生效。 [应用配置](../app/README.md#板端部署配置) · [主组件构建文件](https://github.com/shenghaotu81-droid/pnx-maixcam-app/blob/main/main/CMakeLists.txt)
- **启用 TAG 跟随时**，打开 TAG 开关，把已标定的板端 `pose.yaml` 补上 AprilTag ID 和实际尺寸，更新部署仓与板上的 `/root/config/pose.yaml`。用同时可见的 MARK 和 TAG 验证 MARK 优先，再分别遮挡两个目标，核对 MARK 超时后接管、TAG 超时后归零以及 MARK 重检当帧恢复。 [应用配置](../app/README.md#板端部署配置)
- **接入动作库构建时**，部署仓的 `main/CMakeLists.txt` 需同时纳入 app 和 localization，`config/` 补上 [actions.yaml](../app/config/actions.yaml)。当前跟随测试仍用 `app-test.yaml`，不要求板上已有动作配置。
- **升级到 0.1.12 时**，按 [controller.yaml](../controller/config/controller.yaml) 更新部署仓及板上 `/root/config/controller.yaml`。在 `position` 下把 0.1.11 的 `feedforward_gain` 原值分别写入 `feedforward_gain_x` 和 `feedforward_gain_y`，删掉旧键。从更早版本升级时，将 `gain` 换成同值的 `gain_x` 和 `gain_y`，两个前馈系数均取 1.0。保留已调好的航向和滤波参数，重启生效。[位置增益与前馈调整报告](controller-position-gains-report.md)
- **从 0.1.12 升级到 0.1.13 时**，沿用板上现有配置。启动后在原日志中按 `START` 分段，逐帧追加 `DATA` 指令和反馈。[跟随日志与导出](../app/docs/follow-log-report.md)
- **从 0.1.13 升级到 0.1.14 时**，沿用板上现有配置。`START` 末尾新增 `heading_gain` 和 `yaw_alpha`，新旧日志可在同一文件中按启动段绘图。[日志说明](../app/docs/follow-log-report.md)
- **准备升级**，沿用 `app.yaml` 的 `id`，把 `version` 增到新版本，例如 `'0.1.1'`。需要让试验版和正式状态机版共存时，给它们不同的 App ID 和板端配置目录。

## 2. 打包并安装

新终端若还没有路径变量，执行前两行。用虚拟环境的终端先激活现有环境。

```bash
export MAIXCDK_PATH="$HOME/projects/MaixCDK"
export PNX_VISION_DIR="$HOME/projects/pnx-intramural-robot/vision"
maixcdk release -p maixcam --toolchain-id default
```

在 `dist/` 取本次版本的 ZIP。先结束板上正在运行的旧版，再在应用商店扫新包的二维码。以下以 App ID `pnx_vision`、版本 `0.1.1` 为例，执行时使用 `app.yaml` 中的实际值。

```bash
maixtool deploy --pkg dist/pnx_vision_v0.1.1.zip
```

也可以用 SSH 安装，把下面的地址换成板子 IP。

```bash
scp dist/pnx_vision_v0.1.1.zip root@192.168.1.50:/root/
ssh root@192.168.1.50 'app_store_cli install /root/pnx_vision_v0.1.1.zip'
```

## 3. 同步改过的配置并启动

当前入口读的是 **`/root/config`**。如果本版更新了 YAML，安装后在**板上的 SSH 终端**复制变更文件。下面以 `detector.yaml` 为例。只改代码时沿用板上现有的配置，换入口后以新程序读取的目录为准。性能对照保存运行时读取的 YAML。第五轮首跑工作白阈为 175，复测时板上的 9 份配置已与部署仓一致，实际工作白阈为 232。 [第五轮两份配置与回放](performance/board/round-5/maixcam-pro-board-profile-round5.md#数据口径与配置差异)

```bash
cp /maixapp/apps/pnx_vision/config/detector.yaml /root/config/
```

按 `app.yaml` 中的显示名称从板上启动器打开视觉 App，复测这次改动。新增状态机流程时，测一次 Auto 进入、对应的状态转换和 Manual/Fault 退出。若加入投放，联调事件、动作 ACK 和超时重发。启动报错时查看板端日志，复现后先保存再重启。 [配置与日志](../app/README.md#板端部署配置) · [串口协议 v0.5](../../protocol/Serial-Communication-Protocol-v0.5.md)

## 4. 回退

**已有旧包。** 先退出板上正在运行的 App，按第 2 节安装原来使用的 ZIP。此次从 v0.1.6 回到 OpenCV 4.9 时，使用部署仓 `dist/<App ID>_v0.1.5.zip`，App ID 以 `app.yaml` 为准。如果板上拒绝降级，在应用商店按当前显示名称卸载，再安装旧 ZIP。此版本的运行配置在 `/root/config`，从 v0.1.6 回到 v0.1.5 可以直接沿用。回退跨度更大且配置格式发生变化时，恢复对应旧版的配置备份。 [Sipeed 安装与卸载说明](https://wiki.sipeed.com/maixpy/doc/zh/basic/app.html)

**需要用 4.9 重新打包。** 在当前部署仓建一个独立工作树，沿用已经准备好的依赖、配置和第 2 节的环境变量。这里的 `206f1b2` 是切换 OpenCV 前的部署提交，`PNX_VISION_DIR` 可以继续指向当前可用 4.9 构建的视觉源码。若也要恢复旧算法版本，把它指向当时的视觉源码。

```bash
git worktree add --detach ../pnx-maixcam-app-opencv49 206f1b2
ln -s "$PWD/deps" ../pnx-maixcam-app-opencv49/deps
ln -s "$PWD/config" ../pnx-maixcam-app-opencv49/config
cd ../pnx-maixcam-app-opencv49
maixcdk release -p maixcam --toolchain-id default
```

旧工作树使用 `deps/opencv/` 中的 OpenCV 4.9 头文件和三个 PnP 补充库、原来的 AprilTag 静态库，以及板上固件提供的 4.9 基础库。若旧依赖已清理，按历史首装文档的 OpenCV 4.9 章节恢复。新包位于该工作树自己的 `dist/`，保留现用部署仓和 v0.1.6 的打包目录。 [旧版依赖准备](https://github.com/shenghaotu81-droid/pnx-intramural-robot/blob/50a8b81/vision/docs/maixcam-app-first-build.md#opencv-490)
