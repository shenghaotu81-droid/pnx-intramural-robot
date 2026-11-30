# PNX 校内赛 MaixCAM App 部署指南

固定板端工程为 `~/projects/pnx-maixcam-app`。比赛仓库 `pnx-intramural-robot` 提供源码和默认配置，板端工程管理 MaixCDK 构建、App 元数据和发布包。依赖、配置副本、构建产物都保存在板端工程下，可在后续版本复用。 [板端工程仓库](https://github.com/shenghaotu81-droid/pnx-maixcam-app) · [`capture_cpp` 的 App 部署方式](../tools/capture_cpp/README.md#构建与上板)

本指南基于 **MaixCAM / MaixCAM-Pro、RISC-V musl、MaixCDK `83f8b8d`**，覆盖从零准备依赖、搭建 App 工程、打包、安装和验收。首版使用现有 MARK 跟随测试入口，包名为 `app_test_v0.1.0.zip`。后续版本沿用同一板端工程，按实际功能调整入口和配置。 [首版入口](../app/tools/app-test/main.cpp)

## 1. 准备构建环境

### 1.1 安装系统工具

新装的 x86_64 Ubuntu 24.04 或 WSL 环境可用下面的命令准备工具。CMake 需为 3.24 或更新版本，以支持第 2 节的 AprilTag 构建参数。已有工具可直接继续。 [Sipeed 快速开始](https://wiki.sipeed.com/maixcdk/doc/zh/)

```bash
sudo apt update
sudo apt install git build-essential cmake autoconf automake libtool binutils file p7zip-full curl openssh-client python3 python3-venv
```

### 1.2 获取三个仓库

在 x86_64 Linux 或 WSL 的 Linux 文件系统中将三个仓库并排放在 `~/projects`。已有仓库可直接使用，只对缺少的目录执行对应的 `git clone`。比赛仓库选择要部署的版本，下面的 `feat/app-test` 用于复现首版。SDK 若已在使用中的分支上，先核对版本，再决定是否切换。

```bash
mkdir -p "$HOME/projects"
git clone --branch feat/app-test https://github.com/shenghaotu81-droid/pnx-intramural-robot.git "$HOME/projects/pnx-intramural-robot"
git clone https://github.com/Sipeed/MaixCDK.git "$HOME/projects/MaixCDK"
git -C "$HOME/projects/MaixCDK" switch --detach 83f8b8d456813932526601a40757bdafe452e718
git clone git@github.com:shenghaotu81-droid/pnx-maixcam-app.git "$HOME/projects/pnx-maixcam-app"
```

如果需要从空目录复原板端工程，在 `~/projects/pnx-maixcam-app` 建目录，按第 3 节创建完整的 `CMakeLists.txt`、`main/CMakeLists.txt`、`app.yaml` 和 `.gitignore`。第 2 节的依赖准备对两种方式都适用。

### 1.3 安装 Python 工具并设置路径

首次安装 `maixcdk` 和 `maixtool` 时，使用 SDK 的 Python 依赖清单。已有可用环境可以直接设置下方的路径。

```bash
python3 -m venv "$HOME/projects/.venv-maixcdk"
source "$HOME/projects/.venv-maixcdk/bin/activate"
python3 -m pip install -r "$HOME/projects/MaixCDK/requirements.txt"
```

在同一个终端执行后续步骤。重新打开终端时，重新激活所用环境并设置变量。WSL 中 Windows D 盘对应 `/mnt/d`。将 `pnx_archive` 改为团队提供的 PnP 归档路径，下方以首版使用的路径为例。解包和构建都在 Linux 目录中进行。

```bash
export PNX_VISION_DIR="$HOME/projects/pnx-intramural-robot/vision"
export MAIXCDK_PATH="$HOME/projects/MaixCDK"
export PNX_APP_DIR="$HOME/projects/pnx-maixcam-app"
pnx_archive='/mnt/d/Personal/Study/26-27Fall/PNX/校内赛/仓库/Maixcam/更新与适配/在+MaixCDK+中编译和使用PnP.7z'
pnx_deps="$PNX_APP_DIR/deps"
mkdir -p "$PNX_APP_DIR/main" "$PNX_APP_DIR/config"
mkdir -p "$pnx_deps/src" "$pnx_deps/opencv/include" "$pnx_deps/opencv/lib"
git -C "$PNX_VISION_DIR" rev-parse --short HEAD
git -C "$MAIXCDK_PATH" rev-parse --short HEAD
printf 'App 工程目录 %s\n' "$PNX_APP_DIR"
```

以下是该 SDK 版本 MaixCAM 默认工具链和预编译 OpenCV 的缓存路径。若缓存还没有，先运行 `(cd "$MAIXCDK_PATH/examples/camera_display" && maixcdk build -p maixcam --toolchain-id default)`，再检查下面的路径。已有的 `capture_cpp` 交叉编译环境也可复用。

```bash
pnx_cv_sdk="$MAIXCDK_PATH/dl/extracted/opencv/opencv4/opencv4_lib_maixcam_musl_4.9.0"
pnx_toolchain="$MAIXCDK_PATH/dl/extracted/toolchains/maixcam/host-tools/gcc/riscv64-linux-musl-x86_64/bin/riscv64-unknown-linux-musl"
"${pnx_toolchain}-g++" -dumpmachine
test -f "$pnx_cv_sdk/dl_lib/libopencv_core.so.409"
```

## 2. 准备 PnP 和 AprilTag

在固定工程的 `deps/` 内准备依赖。首次构建时执行本节，之后继续使用同一 MaixCAM SDK 和库版本时可复用已生成的文件。若更换 SDK 或工具链，按目标板的 OpenCV 版本和 ABI 准备对应的库。

### OpenCV 4.9.0

PnP 用的是 OpenCV `calib3d` 模块。MARK 位姿走 `solvePnPGeneric(..., SOLVEPNP_IPPE)`，adapter 调 `Rodrigues` 转航向。SDK 自带的 MaixCAM OpenCV 4.9.0 裁掉了 `calib3d`、`features2d`、`flann`。学长的 `.7z` 里正好有这三个模块的 `.so.409` 和一份 PDF，缺少 C++ 头文件。三个库均为 RISC-V 64 位 ELF，依赖 musl 的 `libc.so`，`calib3d` 导出本项目调用的两个符号。头文件取自同版本 OpenCV 源码。 [MARK 位姿](../pipeline/src/pose/estimation/pose_estimator.cpp#L77) · [OpenCV 4.9.0 PnP 文档](https://docs.opencv.org/4.9.0/d5/d1f/calib3d_solvePnP.html)

```bash
mkdir -p "$pnx_deps/pnp"
7z x "$pnx_archive" "-o$pnx_deps/pnp"
curl -fL -o "$pnx_deps/src/opencv-4.9.0.tar.gz" https://codeload.github.com/opencv/opencv/tar.gz/refs/tags/4.9.0
tar -xf "$pnx_deps/src/opencv-4.9.0.tar.gz" -C "$pnx_deps/src" \
  opencv-4.9.0/modules/calib3d/include \
  opencv-4.9.0/modules/features2d/include \
  opencv-4.9.0/modules/flann/include
for pnx_module in calib3d features2d flann; do
  cp -a "$pnx_deps/src/opencv-4.9.0/modules/$pnx_module/include/opencv2" "$pnx_deps/opencv/include/"
  cp "$pnx_deps/pnp/libopencv_$pnx_module.so.409" "$pnx_deps/opencv/lib/"
done
for pnx_so in "$pnx_deps"/opencv/lib/*.so.409; do
  ln -sfn "${pnx_so##*/}" "${pnx_so%.409}"
done
readelf -d "$pnx_deps/opencv/lib/libopencv_calib3d.so.409" | grep NEEDED
```

构建时通过 MaixCDK 的 `opencv` 组件链接基础模块，板上沿用系统自带的 4.9.0 基础库。App 的 `dl_lib` 随包携带三个补充模块。它们用原始 `.so.409` 文件名供运行时加载，无版本号的软链接只用于交叉链接。

### AprilTag 3

本轮 `pose.yaml` 保持 `tag.allowed_ids: []`，运行时只处理 MARK。现有 `Pipeline` 仍引用 `TagDetector`，所以构建时需要 AprilTag 3。用同一套工具链将上游 **v3.4.5** 编成静态库。 `--compile-no-warning-as-error` 让该工具链对上游 `image_u8x3.c` 的分配大小提示保留为警告。 [管线构造](../pipeline/src/pipeline/pipeline.cpp#L18) · [配置](../pipeline/config/pose.yaml) · [上游 v3.4.5 构建文件](https://github.com/AprilRobotics/apriltag/blob/v3.4.5/CMakeLists.txt)

```bash
curl -fL -o "$pnx_deps/src/apriltag-3.4.5.tar.gz" https://codeload.github.com/AprilRobotics/apriltag/tar.gz/refs/tags/v3.4.5
tar -xf "$pnx_deps/src/apriltag-3.4.5.tar.gz" -C "$pnx_deps/src"
cmake --compile-no-warning-as-error -S "$pnx_deps/src/apriltag-3.4.5" -B "$pnx_deps/apriltag-build" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=riscv64 \
  -DCMAKE_C_COMPILER="${pnx_toolchain}-gcc" \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_PYTHON_WRAPPER=OFF \
  -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_INSTALL_PREFIX="$pnx_deps/apriltag"
cmake --build "$pnx_deps/apriltag-build" --parallel 4
cmake --install "$pnx_deps/apriltag-build"
test -f "$pnx_deps/apriltag/include/apriltag/apriltag.h"
test -f "$pnx_deps/apriltag/lib/libapriltag.a"
```

## 3. 定义、配置和构建 App

从固定仓库克隆后，可以直接使用其中的工程文件。从空目录重建时，把以下完整样例保存到 `$PNX_APP_DIR`。板端工程通过 `PNX_VISION_DIR` 直接编译比赛仓库里的入口和车载模块，显式接入 OpenCV 和 AprilTag。比赛仓库中的 `vision/CMakeLists.txt` 和 `app-test/CMakeLists.txt` 是常规 CMake 入口。板端安装包只包含板端程序及其运行依赖和配置。

```text
pnx-maixcam-app/
├── CMakeLists.txt
├── main/CMakeLists.txt
├── app.yaml
├── .gitignore
├── deps/        本机准备的 OpenCV 和 AprilTag
├── config/      从比赛仓库复制的板端配置
├── build/       交叉编译产物
└── dist/        App 安装包
```

### 工程根目录的 `CMakeLists.txt`

```cmake
cmake_minimum_required(VERSION 3.16)
set(CMAKE_BUILD_RPATH_USE_ORIGIN TRUE)
include(${SDK_PATH}/tools/cmake/compile.cmake)
project(${PROJECT_ID})

if(NOT PLATFORM_MAIXCAM)
    message(FATAL_ERROR "Build this app with -p maixcam")
endif()
```

### `main/CMakeLists.txt`

```cmake
set(vision_dir "$ENV{PNX_VISION_DIR}")
set(deps_dir "${CMAKE_CURRENT_LIST_DIR}/../deps")

list(APPEND ADD_SRCS "${vision_dir}/app/tools/app-test/main.cpp")
foreach(module IN ITEMS camera controller adapter serial display)
    file(GLOB sources CONFIGURE_DEPENDS "${vision_dir}/${module}/src/*.cpp")
    list(APPEND ADD_SRCS ${sources})
    list(APPEND ADD_INCLUDE "${vision_dir}/${module}/include")
endforeach()
foreach(module IN ITEMS config detection pose tracking pipeline)
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS
        "${vision_dir}/pipeline/src/${module}/*.cpp")
    list(APPEND ADD_SRCS ${sources})
    list(APPEND ADD_PRIVATE_INCLUDE "${vision_dir}/pipeline/src/${module}")
endforeach()
list(APPEND ADD_INCLUDE
    "${vision_dir}/pipeline/include"
    "${deps_dir}/opencv/include"
    "${deps_dir}/apriltag/include"
)
list(APPEND ADD_STATIC_LIB "${deps_dir}/apriltag/lib/libapriltag.a")
foreach(module IN ITEMS calib3d features2d flann)
    list(APPEND ADD_DYNAMIC_LIB "${deps_dir}/opencv/lib/libopencv_${module}.so.409")
endforeach()
list(APPEND ADD_REQUIREMENTS vision opencv FFmpeg sophgo-middleware pthread m)

register_component()
target_compile_features(main PRIVATE cxx_std_17)
```

### `app.yaml`

```yaml
id: app_test
name: MARK Follow Test
name[zh]: MARK 跟随测试
version: '0.1.0'
author: PNX Intramural Robot
desc: Test MARK tracking, chassis commands and preview.
files:
  app.yaml: app.yaml
  config: config
```

### `.gitignore`

```gitignore
deps/
config/
build/
dist/
```

### 同步配置并构建

发布前从比赛仓库同步本版板端配置。 `pose.yaml` 相对引用 `calibration.yaml`，`tracking.yaml` 相对引用 `tracking_profile.yaml`，配套文件一起复制。先用 1440×1080、BGR888、单缓冲验证出图，位姿精度测试使用与这块板的镜头及图像尺寸匹配的标定。若本地 `config/` 有专用板端标定，复制前检查对应文件。版本号取自 `app.yaml`，升级同一 App 时在打包前递增。 [相机配置](../camera/config/camera.yaml) · [标定与分辨率](resolution-change-impact.md#比赛标定的适用条件)

```bash
cp "$PNX_VISION_DIR"/{camera/config/camera,adapter/config/adapter,controller/config/controller,serial/config/serial}.yaml "$PNX_APP_DIR/config/"
cp "$PNX_VISION_DIR"/pipeline/config/{detector,pose,calibration,tracking,tracking_profile}.yaml "$PNX_APP_DIR/config/"
cd "$PNX_APP_DIR"
maixcdk release -p maixcam --toolchain-id default
```

在板端工程目录从 `app.yaml` 读取本次 App ID 和版本。后续命令共用这些变量，首版对应 `build/app_test` 和 `dist/app_test_v0.1.0.zip`。 `readelf -l` 应显示 RISC-V musl 加载器，ZIP 中应包含程序、配置和三个 OpenCV 补充模块。

```bash
cd "$PNX_APP_DIR"
pnx_app_info="$(python3 -c 'import yaml; a = yaml.safe_load(open("app.yaml")); print(a["id"], a["version"])')"
read -r pnx_app_id pnx_app_version <<< "$pnx_app_info"
pnx_zip_name="${pnx_app_id}_v${pnx_app_version}.zip"
pnx_package="$PNX_APP_DIR/dist/$pnx_zip_name"
pnx_install_dir="/maixapp/apps/$pnx_app_id"

file "build/$pnx_app_id"
readelf -l "build/$pnx_app_id" | grep interpreter
readelf -d "build/$pnx_app_id" | grep -E 'NEEDED|RPATH|RUNPATH'
python3 -m zipfile -t "$pnx_package"
python3 -m zipfile -l "$pnx_package" | grep -E "$pnx_app_id[[:space:]]|app.yaml|config/|libopencv_"
```

## 4. 安装到板子并启动

沿用第 3 节生成的包路径和 App ID。在电脑终端把示例 IP 换成 MaixCAM 设置界面显示的地址。

```bash
pnx_board=192.168.1.50
```

电脑和板子在同一局域网时，可以运行 `maixtool deploy --pkg "$pnx_package"`，在板端应用商店扫二维码。也可把 ZIP 传到板子并走下面的命令行安装。 [Sipeed 应用安装说明](https://wiki.sipeed.com/maixpy/doc/zh/basic/app.html)

```bash
scp "$pnx_package" "root@$pnx_board:/root/$pnx_zip_name"
ssh "root@$pnx_board" "app_store_cli install '/root/$pnx_zip_name'"
```

首版入口读取 `/root/config`，第一次启动前把安装目录下的配置复制到该目录。若板上已有自用配置，先检查差异，再决定采用哪一份。此后按程序版本需要同步配置，正式入口变更路径时以该入口为准。 [入口的配置路径](../app/tools/app-test/main.cpp#L26)

```bash
ssh "root@$pnx_board" "
  test -f '$pnx_install_dir/config/pose.yaml' &&
  mkdir -p /root/config &&
  cp '$pnx_install_dir'/config/*.yaml /root/config/
"
```

退出相机预览或采集应用，再从启动器打开 `app.yaml` 对应的应用，首版显示 **MARK 跟随测试**。也可以 SSH 运行同一个已安装的程序，方便在终端查看加载器报错和用 Ctrl+C 结束。首版没有触屏退出按钮，从启动器打开后可用 SSH 执行 `killall app_test` 结束。

```bash
ssh -t "root@$pnx_board" "cd '$pnx_install_dir' && './$pnx_app_id'"
```

首版从启动器打开时也会把 `stderr` 写入板上的 `/root/app_test.log`。现场可以离线跑，之后联机取回。程序每次启动都会重建这份日志，复现问题后先保存日志再重新启动。 [日志入口](../app/tools/app-test/main.cpp#L26)

```bash
ssh "root@$pnx_board" 'tail -n 60 /root/app_test.log'
scp "root@$pnx_board:/root/app_test.log" .
```

## 5. 按两阶段验收

1. **视觉冒烟。** C 板可先不接线，MaixCAM 的 `/dev/ttyS1` 要能正常打开。看到实时画面后放入一个 MARK，确认出现角点框、`MEASURED` 和车体系位置。没有 C 板时，屏幕上的下发速度为 0，实测速度区留空。只出现角点框时，进一步核对位姿标定和跟踪配置。
2. **C 板联调。** 接 UART1，A18 是 RX、A19 是 TX，交叉接对端 TX/RX，共地，默认 115200、8N1。先在轮子离地的条件下确认速度方向。让 C 板重新发 `0x0011 Auto`，检查它收到 `0x0003 ACK` 和视觉侧发出的 `0x0001`，并观察 `0x0014` 实测反馈。再发 `Manual` 或 `Fault`，确认视觉重新发送零速。屏幕固定写 `FOLLOW`，接管状态以 C 板日志或串口帧为准。实际记录 `0x0001` 的发送间隔，协议要求至少 20 Hz，控制板超过 100 ms 未收包会清零。 [串口接线与配置](../serial/README.md) · [协议 v0.5](../../protocol/Serial-Communication-Protocol-v0.5.md#5-规则)

| 现象 | 先查 |
| --- | --- |
| CMake 找不到入口或比赛模块的源码 | 核对 `PNX_VISION_DIR` 是否已导出，并指向当前要部署的比赛仓库的 `vision/`。 |
| 编译找不到 `opencv2/calib3d.hpp` 或 `opencv2/features2d.hpp` | 核对 4.9.0 的三个模块头文件是否都复制到了 `deps/opencv/include/opencv2/`。 |
| 链接器找不到 `-lopencv_calib3d` | 核对 `.so.409` 和同目录的 `.so` 软链接，确认 `file` 显示 RISC-V。 |
| 板上弹回菜单，日志为空 | SSH 运行同一个可执行文件看加载器报错。核对安装目录的 `dl_lib/` 及 ZIP 清单。 |
| 板上缺少 `libopencv_core.so.409` 或 `libopencv_imgproc.so.409` | 核对板端系统 OpenCV 版本。此构建使用 MaixCDK 4.9.0 的基础库 ABI。 |
| 有图、有框，位置和速度一直不显示 | 核对 `/root/config` 的标定尺寸、MARK 实物四点模型、`tracking.yaml` 及对应 profile 文件。 |
| 没有画面，日志报 `uart open failed` | 检查 `/root/config/serial.yaml` 和板上的 `/dev/ttyS1`。接线与串口设备能否打开是两项独立检查。 |
| 已有位置，但串口下发一直是零 | 确认 C 板在本次视觉进程启动后已重新发过 `0x0011 Auto`，再用偏离期望位置的 MARK 验证。 |

## 6. 发布后续版本

日常更新从同一个 `pnx-maixcam-app` 发布。若仅修改现有源码中的算法或控制逻辑，切到要发布的比赛源码版本，按第 3 节同步配置、递增 App 版本号并重新打包，再安装与验收。工具链、OpenCV 及 AprilTag 版本一致时可复用 `deps/`。搭建完整状态机或新增影响打包的功能时，按下面几项更新。

1. **CMake 入口。** 把 `main/CMakeLists.txt` 中的测试 `main.cpp` 替换为正式入口，并将状态机的源文件或库及其头文件目录纳入 `main` 组件。一个 App 保留一个 `main()`。
2. **配置和应用包。** 把状态机新增配置加入打包清单，板上配置同步以正式入口读取的路径为准。若启用 AprilTag，在 `pose.yaml` 里填实际使用的 ID 和对应边长。沿用同一 App ID 时递增 `app.yaml` 的版本号。需要把跟随试验版和状态机版同时留在启动器时，给状态机版使用独立的 App ID 和配置目录。 [位姿配置](../pipeline/config/pose.yaml)
3. **板端验收。** 先复跑本指南的相机、MARK 和 Auto 冒烟，再按实际状态图逐条验证转换。若接入投放流程，核对 C 板事件、动作 ACK、超时重发及返回 Manual 或 Fault 后的输出。 [串口协议 v0.5](../../protocol/Serial-Communication-Protocol-v0.5.md)

## 已验证范围

首版用比赛仓库 `dd86944` 的测试入口和 MaixCDK `83f8b8d` 完成了交叉编译与打包。ZIP 校验通过，含 RISC-V musl 可执行文件、九份配置和三个 PnP 补充库。可执行文件的运行库搜索路径包含 `$ORIGIN/dl_lib`。固定板端仓库的 `e5430d5` 使用相同的 CMake 和 `app.yaml` 定义。本次核对了固定仓库布局和模板。板上安装、启动器运行、相机出图和 C 板联调待实机验证。
