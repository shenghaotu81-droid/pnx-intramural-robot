# MaixCAM App 版本更新

适用于已完成首装的环境。以下电脑命令默认在 **`~/projects/pnx-maixcam-app`** 执行，直接使用现有 SDK、Python 环境、`deps/` 和已调好的 `config/`。

部署工程打包[正式程序](../app/README.md#正式主程序)，应用 ID 为 `pnx_vision`，显示名为 **PNX 视觉**，从 0.1.0 起单独计版本。[跟随工具](../app/tools/app-test/README.md#构建)沿用原 ID，独立打包，直接读板上已有配置。两应用共用 `/root/config` 中的各库参数，切换前先退出正在运行的应用。

## 1. 保存源码和准备本版配置

在比赛仓库保存要部署的代码。板端工程通过 `PNX_VISION_DIR` 读取当前工作区，已保存的本地修改也会编进包里。

- **改已有 `.cpp` 或 `.hpp`**，直接打包。新增 `.cpp` 落在 `main/CMakeLists.txt` 已扫描的目录时会自动纳入。换入口、新增其他目录或接入新的库时，更新该 CMake 文件里的源码、头文件路径或链接依赖。
- **新增或修改 YAML**，把对应文件放到部署仓库的 `config/`，打包时会带上整个目录。例如 `cp ../pnx-intramural-robot/vision/pipeline/config/detector.yaml config/`。只改代码时直接沿用现有配置，保留实机标定和已调好的参数。
- **准备升级**，沿用部署仓根目录 `app.yaml` 的 `id`，递增 `version`，例如从 `'0.1.0'` 升到 `'0.1.1'`。同步更新[逐轮日志](../app/src/auto_log.cpp)文件头和[日志测试](../app/tests/auto_log_test.cpp)中的版本号。保留上版 ZIP 和对应的板端配置。
- **首次切到正式程序**，比赛仓须含 [main.cpp](../app/main.cpp) 和串口取消接口。部署仓的[主组件](https://github.com/shenghaotu81-droid/pnx-maixcam-app/blob/main/main/CMakeLists.txt)编译正式入口和各库。`config/` 随包带[主程序配置](../app/config/app.yaml)和[动作配置](../app/config/actions.yaml)。上板前先核对[联调条件](../app/docs/main-design.md#联调条件)。

### 历次配置迁移

- **从 1.0.9 升级到 1.0.10 时**，将 `search_left_heading_rad: -0.5` 合入板上 `/root/config/app.yaml`，右界核对为 `0.5`，重启生效。 [摆扫配置和核包](../app/docs/main-scan-bounds-report.md)
- **升级正式版 1.0.9 时**，先备份 `/root/config`。合入部署仓的四份配置。app.yaml 更新直行 1.5 s、MARK 扫角 1.0 rad、横扫 1.42 m / 0.30 m/s、RFID 两轴重试各 0.15 m、投放 y 容差 0.04 m 和相对速度 0.25 m/s。adapter.yaml 更新 RFID 中心为 `[1.27, 0.09]` m。controller.yaml 的航向增益取 0.65。actions.yaml 的 TAG 横移速度取 −0.40 m/s。板端改动后重启。 [参数迁移与验证](../app/docs/main-match-report.md)
- **升级正式版 1.0.8 时**，备份板上的 `/root/config`，将 `enter_drive_speed_mps: 0.3`、`enter_drive_time_s: 0.7`、`approach_lookahead_s: 0.3`、`deliver_tolerance_x_m: 0.05` 合入 `app.yaml`。将 `follow_target_position: [0.27, 0.05]`、`approach_target_position: [0.70, 0.09]` 合入 `adapter.yaml`。前两项任一为 0 就直接扫描。重启后从正常起点核对直行距离和切换，再检查投放与近距退让。 [实施报告](../app/docs/main-enter-drive-report.md)
- **升级正式版 1.0.7 时**，在板上 `/root/config/app.yaml` 增加 `log_enabled: 1`，同步实车基线 `deliver_relative_speed_max_mps: 0.2`，重启生效。未配开关时不写日志。检查每轮 Auto 的 CSV 文件头和投放窗口，比赛前设 `log_enabled: 0` 并重启。 [导出与排查](../app/README.md#auto-逐轮日志) · [实施报告](../app/docs/main-auto-log-report.md)
- **升级正式版 1.0.6 时**，先备份板上的 `/root/config`。按[三份配置迁移清单](../app/docs/main-search-recovery-report.md#板端配置迁移)更新 `adapter.yaml`、`actions.yaml` 和 `app.yaml`，重启生效。开局转速从调试用的 0 恢复为 0.2 rad/s。丢检转速独立配置，原来的大角度摆扫和动作库左右界已删除。近距预测设为 0 可单独对照原来的距离判断。
- **升级正式版 1.0.5 时**，在板上 `/root/config/app.yaml` 增加 `bearing_lookahead_s: 0.2` 并重启。缺项也取 0.2 s，设为 0 只恢复一帧预测，关闭方位限制仍将任一方位界设为 0。保留板端近距线 0.22 m 和退让增益 1.5。跟随和旋转重找 TAG 时也可主动退让。方位压停仍保留退速。[改动与核包](../app/docs/main-bearing-lookahead-report.md)
- **升级正式版 1.0.4 时**，在板上 `/root/config/app.yaml` 增加 `approach_recovery_gain: 1.5`，缺项也会启用。保留板端 `min_distance_m: 0.22` 及其他实测参数。仅跟随和重找 MARK 时主动退让。增益设为 0 恢复只禁止靠近，近距线设为 0 则关闭整项保护。改后重启。[退让与核包](../app/docs/main-approach-recovery-report.md)
- **升级正式版 1.0.3 时**，沿用板上 `/root/config/gyro.yaml`，缺少 `scale` 时取 1.0。需要修正角速度比例时，用陀螺测试工具 0.1.1 [按已知转角标定](../gyro/README.md#比例标定)，在原配置中补入 `scale`，重启生效。 [实施与核包](../gyro/docs/gyro-scale-report.md)
- **升级正式版 1.0.2 时**，从安装包将 `config/gyro.yaml` 补到板端 `/root/config`，按实际安装确认轴和符号。启动时保持车体静止，待校准完成再进入 Auto。沿用原跟随参数，并合入下条正式程序改动的配置。 [陀螺配置](../gyro/README.md#配置-gyroyaml) · [核包与验证](../gyro/docs/gyro-implementation-report.md)
- **更新正式程序的跟随与摆扫时**，将 [主程序配置](../app/config/app.yaml) 的新增键合入板端的 `/root/config/app.yaml`，删除 `full_circle_scan_angular_velocity_radps` 和 `omega_limit_bearing_rad`。其余已调参数继续沿用。新增配置的含义和默认值见[跟随改动报告](../app/docs/main-follow-implementation-report.md)。

下面保留各库和原跟随工具的升级记录。检测开关、500 ms 平移保护及 0.1.12 至 0.1.14 的版本号属于跟随工具。正式程序按阶段选择目标，两应用共用控制器的分轴配置。

- **更新到双灰度 Pipeline 时**，可在已调好的 `detector.yaml` 里删掉 `preprocess.work_width/work_height`，在 `corner` 下写入 `roi_margin_px: 48`。保留板端使用的两级白阈、epsilon 和安装映射。具体配置迁移见 [离线验证报告](performance/implementation/pipeline-grayscale-roi.md)。
- **启用 VPSS 双灰度的版本**，将新版 `camera.yaml` 合入部署仓库及板上的 `/root/config`。新增 `work_width: 832`、`work_height: 624`，删掉旧的 `format: "BGR888"`。保留实机标定和已有检测参数作为首轮对照，板测后单独记录 NV21 的白阈。 [板测验收项](performance/implementation/maixcam-pro-vpss-vo.md)
- **更新 MARK 粗检时**，用现有部署仓库重新打包，沿用板上调好的 `detector.yaml`。透视归一和四片局部成框的板端配置回放使用粗白阈 232、原图白阈 175、候选凸包简化基准 4.5。 [透视归一实施](performance/implementation/pipeline-mark-robustness.md) · [板外亮片排除实施](performance/implementation/pipeline-mark-clutter.md)
- **更新短 M 精修时**，重新打包并沿用板上已调好的 `detector.yaml`。短 M 重选和外推限制使用现有 epsilon，按实际双图比例换算到原图。 [短 M 精修实施与验收](performance/implementation/pipeline-mark-short-corner.md)
- **更新空读与工作轮廓转存时**，直接重新打包，沿用板上的 YAML 和现有 SDK。 [第五轮第一步实施](performance/implementation/maixcam-pro-poll-contour-move.md)
- **更新到 OpenCV 4.10 RVV 时**，更新部署仓后按下方原命令打包。编译时自动使用随仓提供的头文件和库，安装包带齐八个 `.so.410`，沿用板上的 `/root/config`。保留上一版 ZIP 以便回退。 [换库验证](performance/implementation/maixcam-pro-opencv-rvv-deployment.md) · [回退步骤](#4-回退)
- **更新候选积分图排名时**，用含这项改动的视觉源码递增版本并重新打包，沿用当前的部署依赖和 YAML。 [排名实施](performance/implementation/maixcam-pro-layout-rank-integral.md)
- **更新到航向有界重捕时**，可沿用板上的 `controller.yaml`，缺少 `yaw_filter.reacquire_spread_rad` 时使用默认的 `0.05`。需要调整一致性阈值时，在现有配置的 `yaw_filter` 下写入该字段并同步到板上。 [航向实施与验收](performance/implementation/controller-yaw-reacquisition.md)
- **更新 FOLLOW 平移保护时**，重新打包并沿用板端配置。室内可先测稳定检出和无 MARK 的帧率，连接 C 板后再用 MARK 单目标配置验遮挡、平移归零与重检恢复。 [板测步骤](performance/implementation/follow-translation-freshness.md#下一轮板测)
- **更新到带检测开关的版本时**，将工具的检测配置同步到板上 `/root/config`。两个开关分别以 `1` 启用、`0` 关闭，重启后生效。[工具配置](../app/tools/app-test/README.md#运行)
- **启用 TAG 跟随时**，打开 TAG 开关，把已标定的板端 `pose.yaml` 补上 AprilTag ID 和实际尺寸，更新部署仓与板上的 `/root/config/pose.yaml`。用同时可见的 MARK 和 TAG 验证 MARK 优先，再分别遮挡两个目标，核对 MARK 超时后接管、TAG 超时后归零以及 MARK 重检当帧恢复。 [工具配置](../app/tools/app-test/README.md#运行)
- **接入动作库构建时**，部署仓的 `main/CMakeLists.txt` 需同时纳入 app 和 localization，`config/` 补上 [actions.yaml](../app/config/actions.yaml)。跟随工具仍用自己的检测开关，无需动作配置。
- **升级到 0.1.12 时**，按 [controller.yaml](../controller/config/controller.yaml) 更新部署仓及板上 `/root/config/controller.yaml`。在 `position` 下把 0.1.11 的 `feedforward_gain` 原值分别写入 `feedforward_gain_x` 和 `feedforward_gain_y`，删掉旧键。从更早版本升级时，将 `gain` 换成同值的 `gain_x` 和 `gain_y`，两个前馈系数均取 1.0。保留已调好的航向和滤波参数，重启生效。[位置增益与前馈调整报告](controller-position-gains-report.md)
- **从 0.1.12 升级到 0.1.13 时**，沿用板上现有配置。启动后在原日志中按 `START` 分段，逐帧追加 `DATA` 指令和反馈。[跟随日志与导出](../app/docs/follow-log-report.md)
- **从 0.1.13 升级到 0.1.14 时**，沿用板上现有配置。`START` 末尾新增 `heading_gain` 和 `yaw_alpha`，新旧日志可在同一文件中按启动段绘图。[日志说明](../app/docs/follow-log-report.md)

## 2. 打包并安装

新终端若还没有路径变量，执行前两行。用虚拟环境的终端先激活现有环境。

```bash
export MAIXCDK_PATH="$HOME/projects/MaixCDK"
export PNX_VISION_DIR="$HOME/projects/pnx-intramural-robot/vision"
maixcdk release -p maixcam --toolchain-id default
```

在 `dist/` 取本次版本的 ZIP。先结束板上正在运行的旧版，再在应用商店扫新包的二维码。以下以 App ID `pnx_vision`、版本 `1.0.10` 为例，执行时使用 `app.yaml` 中的实际值。

```bash
maixtool deploy --pkg dist/pnx_vision_v1.0.10.zip
```

也可以用 SSH 安装，把下面的地址换成板子 IP。

```bash
scp dist/pnx_vision_v1.0.10.zip root@192.168.1.50:/root/
ssh root@192.168.1.50 'app_store_cli install /root/pnx_vision_v1.0.10.zip'
```

## 3. 同步改过的配置并启动

首次使用正式程序时，在**板上的 SSH 终端**按[首装步骤](maixcam-app-first-build.md#5-安装和首测)补齐 `/root/config` 中缺失的文件，尤其是 `app.yaml` 和 `actions.yaml`。已有控制器配置保留[实车值](mark-follow-tuning.md#实车基准)。正式程序不读取跟随工具的检测开关。

日常只改代码时沿用板上配置。若本次更新了 YAML，先备份板上参数，确认随包文件已合入实测值后再复制。下面以 `detector.yaml` 为例。性能对照保存运行时读取的 YAML。第五轮首跑工作白阈为 175，复测时板上的 9 份配置已与部署仓一致，实际工作白阈为 232。 [第五轮两份配置与回放](performance/board/round-5/maixcam-pro-board-profile-round5.md#数据口径与配置差异)

```bash
cp /maixapp/apps/pnx_vision/config/detector.yaml /root/config/
```

按 `app.yaml` 中的显示名称从板上启动器打开视觉 App，复测这次改动。核对 Auto 进入、投放事件、动作 ACK、超时重发、Manual/Fault 退出和再次进入。启动报错时查看 `/root/app.log`，复现后先保存再重启。 [配置与日志](../app/README.md#板端部署配置) · [串口协议 v0.5](../../protocol/Serial-Communication-Protocol-v0.5.md)

## 4. 回退

**从正式版 1.0.10 回退。** 重装 1.0.9 ZIP，请同时恢复板上的 `search_left_heading_rad: -0.3`，以复现原扫角。

**从正式版 1.0.9 回退。** 重装 1.0.8 ZIP，恢复升级前备份的 app.yaml、adapter.yaml、controller.yaml 和 actions.yaml，再重启。

**从正式版 1.0.8 回退。** 重装保留的 1.0.7 ZIP，恢复 `app.yaml` 和 `adapter.yaml` 的板端备份，复现原跟随目标及近距预测。

**从正式版 1.0.7 回退。** 重装 1.0.6 后忽略 `log_enabled`，板上的投放速度阈值仍然生效。需要复现实测时恢复对应的配置备份。

**从正式版 1.0.6 回退。** 保留的 1.0.5 ZIP 早于实车基线 `43c962e`。重装后还需恢复升级前备份的三份配置，避免旧版按默认大角度搜索。

**已有旧包。** 先退出板上正在运行的 App，按第 2 节安装原来使用的 ZIP。正式包在部署仓 `dist/`。原跟随工具的 0.1.0 至 0.1.14 在[工具目录](../app/tools/app-test/README.md#历史安装包)的 `dist/archive/`。跟随工具从 v0.1.6 回到 OpenCV 4.9 时选该目录里的 v0.1.5 ZIP。如果板上拒绝降级，在应用商店按当前显示名称卸载，再安装旧 ZIP。此版本的运行配置在 `/root/config`，从 v0.1.6 回到 v0.1.5 可以直接沿用。回退跨度更大且配置格式发生变化时，恢复对应旧版的配置备份。 [Sipeed 安装与卸载说明](https://wiki.sipeed.com/maixpy/doc/zh/basic/app.html)

**跟随工具需要用 4.9 重新打包。** 在独立工作树使用切换 OpenCV 前的部署提交 `206f1b2`、匹配旧入口布局的比赛源码和旧版配置。以下示例使用旧视觉提交 `50a8b81` 和本机归档的 v0.1.5 配置。先按第 2 节设置 SDK 环境变量。

```bash
git worktree add --detach ../pnx-maixcam-app-opencv49 206f1b2
git -C ../pnx-intramural-robot worktree add --detach ../pnx-vision-opencv49 50a8b81
ln -s "$PWD/deps" ../pnx-maixcam-app-opencv49/deps
archive="$PWD/../pnx-intramural-robot/vision/app/tools/app-test/dist/archive"
cd ../pnx-maixcam-app-opencv49
python3 -m zipfile -e "$archive"/*_v0.1.5.zip build/previous
cp -r build/previous/*/config .
export PNX_VISION_DIR="$PWD/../pnx-vision-opencv49/vision"
maixcdk release -p maixcam --toolchain-id default
```

旧工作树使用 `deps/opencv/` 中的 OpenCV 4.9 头文件和三个 PnP 补充库、原来的 AprilTag 静态库，以及板上固件提供的 4.9 基础库。若旧依赖已清理，按历史首装文档的 OpenCV 4.9 章节恢复。新包位于该工作树自己的 `dist/`，保留现用部署仓和历史归档。 [旧版依赖准备](https://github.com/shenghaotu81-droid/pnx-intramural-robot/blob/50a8b81/vision/docs/maixcam-app-first-build.md#opencv-490)
