# 从零构建和安装 MaixCAM App

本指南从一台空环境的 x86_64 Ubuntu 24.04 或 WSL 电脑开始，构建并首装 **MaixCAM / MaixCAM-Pro** 的比赛视觉 App。完成首装后，日常改代码走 [MaixCAM App 版本更新](maixcam-app-update.md)。

部署工程打包[正式主程序](../app/README.md#正式主程序)，首版为 `pnx_vision` 0.1.0（PNX 视觉）。跟随工具[独立打包](../app/tools/app-test/README.md#构建)，复用下文的依赖。**上板前先核对[联调条件](../app/docs/main-design.md#联调条件)，尤其是电控投放防重、出口 TAG 和后退距离。**

## 1. 准备主机和仓库

安装 CMake、C/C++ 构建工具、Python 及解包工具。AprilTag 构建需要 CMake 3.24 或更新版本。 [MaixCDK 快速开始](https://wiki.sipeed.com/maixcdk/doc/zh/)

```bash
sudo apt update
sudo apt install git cmake build-essential autoconf automake libtool \
  python3 python3-venv p7zip-full curl openssh-client
```

三个仓库并排放到 `~/projects`。比赛仓库切到本次要部署的分支或提交，MaixCDK 使用已验证的 `83f8b8d`。已有仓库可直接使用。若要手工创建板端工程，用 `mkdir -p pnx-maixcam-app/main` 代替最后一条克隆命令，并按第 3 节复制部署工程文件。

```bash
mkdir -p ~/projects
cd ~/projects
git clone -b feat/vision-formal-main https://github.com/shenghaotu81-droid/pnx-intramural-robot.git
git clone https://github.com/Sipeed/MaixCDK.git
git -C MaixCDK switch --detach 83f8b8d
git clone https://github.com/shenghaotu81-droid/pnx-maixcam-app.git
cd pnx-maixcam-app
```

下面的命令默认在 **`~/projects/pnx-maixcam-app`** 执行。安装 SDK 对应的 Python 工具后，先构建一次 SDK 示例，让 MaixCDK 下载 RISC-V musl 工具链和 SDK 示例所需的依赖。

```bash
export MAIXCDK_PATH="$HOME/projects/MaixCDK"
export PNX_VISION_DIR="$HOME/projects/pnx-intramural-robot/vision"

python3 -m venv ../.venv-maixcdk
source ../.venv-maixcdk/bin/activate
pip install -r "$MAIXCDK_PATH/requirements.txt"

(cd "$MAIXCDK_PATH/examples/camera_display" && maixcdk build -p maixcam --toolchain-id default)
```

## 2. 准备 OpenCV 和 AprilTag

### OpenCV 4.10.0 RVV

部署仓在 `cmake/opencv/` 提供 MaixCAM 的 4.10.0 头文件和八个共享库，包含 PnP 所用的 `calib3d`、`features2d`、`flann`。正常打包时自动解包到 `build/`，并将八个 `.so.410` 放进 App 的 `dl_lib/`。旧版 PnP 压缩包和 `deps/opencv/` 供构建历史版本使用。 [库版本与回放验证](performance/implementation/maixcam-pro-opencv-rvv-deployment.md)

### AprilTag 3.4.5

正式程序按阶段开一路检测。`pose.yaml` 的 `tag.allowed_ids` 为空时管线不会构造 TAG 检测器，退出段将找不到 TAG。用同一 MaixCAM 工具链编译 AprilTag 静态库。 `--compile-no-warning-as-error` 让这版 GCC 的上游分配大小提示保留为警告。 [管线构造](../pipeline/src/pipeline/pipeline.cpp#L18) · [AprilTag 构建选项](https://github.com/AprilRobotics/apriltag/blob/v3.4.5/CMakeLists.txt)

```bash
toolchain="$MAIXCDK_PATH/dl/extracted/toolchains/maixcam"
cc="$toolchain/host-tools/gcc/riscv64-linux-musl-x86_64/bin/riscv64-unknown-linux-musl-gcc"

mkdir -p deps/src
curl -fL https://codeload.github.com/AprilRobotics/apriltag/tar.gz/refs/tags/v3.4.5 \
  -o deps/src/apriltag-3.4.5.tar.gz
tar -xf deps/src/apriltag-3.4.5.tar.gz -C deps/src
cmake --compile-no-warning-as-error \
  -S deps/src/apriltag-3.4.5 -B deps/apriltag-build \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Linux \
  -DCMAKE_SYSTEM_PROCESSOR=riscv64 -DCMAKE_C_COMPILER="$cc" \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_PYTHON_WRAPPER=OFF \
  -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_INSTALL_PREFIX="$PWD/deps/apriltag"
cmake --build deps/apriltag-build -j4
cmake --install deps/apriltag-build
```

## 3. 定义板端工程

从仓库克隆时直接使用现成文件。手工创建时，从部署仓复制根目录的 `CMakeLists.txt`、`app.yaml`、`.gitignore`、`main/CMakeLists.txt` 和整个 `cmake/opencv/`。主组件通过 `PNX_VISION_DIR` 编译比赛仓库里的视觉入口和各模块。部署工程的 `app.yaml` 决定应用 ID、版本和随包资源，后续命令按该文件的值替换示例。 [板端工程仓库](https://github.com/shenghaotu81-droid/pnx-maixcam-app)

### `CMakeLists.txt`

```cmake
cmake_minimum_required(VERSION 3.18)
set(CMAKE_BUILD_RPATH_USE_ORIGIN TRUE)
include(${SDK_PATH}/tools/cmake/compile.cmake)

# MaixCDK 只为这个工程注册 App 私有的 OpenCV 组件。
set(pnx_opencv_component "${CMAKE_CURRENT_LIST_DIR}/cmake/opencv")
macro(add_subdirectory source)
    if("${source}" STREQUAL "${SDK_PATH}/components/3rd_party/opencv")
        _add_subdirectory("${pnx_opencv_component}" ${ARGN})
    else()
        _add_subdirectory(${ARGV})
    endif()
endmacro()
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${pnx_opencv_component}/sdk_abi.hpp>")
project(${PROJECT_ID})

if(NOT PLATFORM_MAIXCAM)
    message(FATAL_ERROR "Build this app with -p maixcam")
endif()
```

### `main/CMakeLists.txt`

直接使用部署仓的定义。主组件以 C++17 编译[正式入口](../app/main.cpp)、视觉管线及 camera、controller、adapter、localization、serial、display、gyro、app，并链接 AprilTag 静态库和 MaixCDK 的 OpenCV 等组件。 [主组件构建文件](https://github.com/shenghaotu81-droid/pnx-maixcam-app/blob/main/main/CMakeLists.txt)

### `app.yaml`

```yaml
id: pnx_vision
name: PNX Vision
name[zh]: PNX 视觉
version: '1.0.10'
author: PNX Intramural Robot
desc: Track MARK, deliver ore and follow the exit AprilTag.
files:
  app.yaml: app.yaml
  config: config
  cmake/opencv/licenses: licenses/opencv
```

### `.gitignore`

```gitignore
deps/
build/
dist/
```

## 4. 准备配置并打包

部署仓的 `config/` 已包含配置。手工创建工程时用下列命令复制模板，再放入这台相机的标定和调试参数。已有实车配置时只补缺少的文件。`pose.yaml` 引用同目录的 `calibration.yaml`，`tracking.yaml` 引用 `tracking_profile.yaml`。当前相机用 1440×1080 原图与 832×624 工作图，VPSS 双路 NV21。相机库模板的 `buff_num` 为 1，部署仓当前为 2。 [应用配置](../app/docs/main-design.md#主程序配置) · [相机配置](../camera/config/camera.yaml) · [标定说明](resolution-change-impact.md#比赛标定的适用条件)

```bash
mkdir -p config
for module in camera adapter controller serial gyro; do
  cp "$PNX_VISION_DIR/$module/config/$module.yaml" config/
done
cp "$PNX_VISION_DIR"/pipeline/config/{detector,pose,calibration,tracking,tracking_profile}.yaml config/
cp "$PNX_VISION_DIR"/app/config/{app,actions}.yaml config/
```

手工复制的 `pose.yaml` 默认未配 TAG。用实测出口 ID 和黑框外边长填写 `tag.allowed_ids` 和 `tag.sizes`，核对安装方向。部署仓现值 ID 0、边长 0.15 m 仍待核实。

配置准备好后打包。安装包位于 `dist/<App ID>_v<版本号>.zip`，1.0.10 包内有 RISC-V musl 程序、十二份正式配置、随板端基线保留的一份跟随工具配置、八个 OpenCV 共享库和许可证。根目录 `app.yaml` 为打包清单，`config/app.yaml` 为主程序参数，`config/actions.yaml` 为动作参数。

```bash
maixcdk release -p maixcam --toolchain-id default
```

## 5. 安装和首测

电脑与板子在同一局域网时，在板端应用商店扫描命令生成的二维码。也可以用 SCP 上传 ZIP 到板上的 `/root/`，再在板上执行 `app_store_cli install /root/pnx_vision_v1.0.10.zip`。以下以 1.0.10 为例，后续以部署工程 `app.yaml` 为准。 [Sipeed 安装说明](https://wiki.sipeed.com/maixpy/doc/zh/basic/app.html)

```bash
maixtool deploy --pkg dist/pnx_vision_v1.0.10.zip
```

正式程序读取 **`/root/config`**。在板上 SSH 终端补齐缺少的文件，包括随包的 `gyro.yaml`。保留该板的实测参数，按[迁移清单](../app/docs/main-search-recovery-report.md#板端配置迁移)核对开局转速、半区摆扫和两种预测时长。确认陀螺轴与正负号，启动校准时保持车体静止。角速度比例 `scale` 缺项取 1.0，板端基线为 1.085，按[已知转角](../gyro/README.md#比例标定)实测后再调。已有的相机标定、阈值和控制器实测值要保留，配置格式有变化时按[升级步骤](maixcam-app-update.md)逐项合并。切换应用前先退出占用相机和串口的程序。 [陀螺配置](../gyro/README.md#配置-gyroyaml)

```sh
mkdir -p /root/config
for file in /maixapp/apps/pnx_vision/config/*.yaml; do
  [ -e "/root/config/${file##*/}" ] || cp "$file" /root/config/
done
```

- **调试日志。** 核对 `/root/config/app.yaml` 中的 `log_enabled: 1` 和 `deliver_relative_speed_max_mps: 0.25`。进入 Auto 后检查 `/root/logs/`，每轮一份 CSV。比赛建议保留日志，关闭显示后重启复测。
- **预览。** 将 `/root/config/app.yaml` 的 `display_enabled` 设为 1，从启动器打开 **PNX 视觉**。C 板可先不接线，`/dev/ttyS1` 仍需能打开。启动显示 `MANUAL MARK`，检查画面、MARK 四角、`MEASURED` 和位置。指令为零，无反馈时实测速度留空。要单独看 TAG，用[跟随工具](../app/tools/app-test/README.md#运行)切换检测开关。
- **C 板联调。** UART1 的 A18 为 RX，A19 为 TX，交叉接收发并共地，默认 115200、8N1。首测先让轮子离地。触发 Auto 后看 `0x0003` ACK、`0x0001` 指令与 `0x0014` 反馈，切回 Manual 或 Fault 后看持续零速。速度帧至少 20 Hz，控制侧超过 100 ms 未收包会清零。[串口说明](../serial/README.md) · [协议 v0.5](../../protocol/Serial-Communication-Protocol-v0.5.md#5-规则)
- **进场设置。** 核对车头和起点。正式调试基线按 0.30 m/s × 1.50 s 保角前进，近距测试将任一项设为 0 后重启。同步 MARK 重找、投放窗口、RFID 对位和航向增益。 [配置迁移](maixcam-app-update.md#1-保存源码和准备本版配置)
- **完整流程。** 按[阶段转移](../app/docs/main-design.md#阶段转移)检查进场直行、搜索、跟随、投放 ACK 和完成事件。退出对正 MARK 后才切 TAG，核对位置、航向和 RFID。再次进入 Auto 应重新找 MARK。比赛关闭显示时改为 0 并重启。

启动失败时查看 `/root/app.log` 末尾，也可通过 SSH 运行 `/maixapp/apps/pnx_vision/pnx_vision`。需要结束进程时可用 `killall pnx_vision`。正式流程见[逐轮日志](../app/README.md#auto-逐轮日志)，单独跟随见[跟随工具日志](../app/tools/app-test/README.md#导出调试数据)。
