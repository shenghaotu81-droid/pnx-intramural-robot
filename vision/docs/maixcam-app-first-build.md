# 从零构建和安装 MaixCAM App

本指南从一台空环境的 x86_64 Ubuntu 24.04 或 WSL 电脑开始，构建并首装 **MaixCAM / MaixCAM-Pro** 的比赛视觉 App。完成首装后，日常改代码走 [MaixCAM App 版本更新](maixcam-app-update.md)。

## 1. 准备主机和仓库

安装 CMake、C/C++ 构建工具、Python 及解包工具。AprilTag 构建需要 CMake 3.24 或更新版本。 [MaixCDK 快速开始](https://wiki.sipeed.com/maixcdk/doc/zh/)

```bash
sudo apt update
sudo apt install git cmake build-essential autoconf automake libtool \
  python3 python3-venv p7zip-full curl openssh-client
```

三个仓库并排放到 `~/projects`。比赛仓库切到本次要部署的分支或提交，MaixCDK 使用已验证的 `83f8b8d`。已有仓库可直接使用。若要手工创建板端工程，用 `mkdir -p pnx-maixcam-app/main` 代替最后一条克隆命令，并在第 3 节填入工程文件。

```bash
mkdir -p ~/projects
cd ~/projects
git clone https://github.com/shenghaotu81-droid/pnx-intramural-robot.git
git clone https://github.com/Sipeed/MaixCDK.git
git -C MaixCDK switch --detach 83f8b8d
git clone https://github.com/shenghaotu81-droid/pnx-maixcam-app.git
cd pnx-maixcam-app
```

下面的命令默认在 **`~/projects/pnx-maixcam-app`** 执行。安装 SDK 对应的 Python 工具后，先构建一次 SDK 示例，让 MaixCDK 下载 RISC-V musl 工具链和基础 OpenCV。

```bash
export MAIXCDK_PATH="$HOME/projects/MaixCDK"
export PNX_VISION_DIR="$HOME/projects/pnx-intramural-robot/vision"

python3 -m venv ../.venv-maixcdk
source ../.venv-maixcdk/bin/activate
pip install -r "$MAIXCDK_PATH/requirements.txt"

(cd "$MAIXCDK_PATH/examples/camera_display" && maixcdk build -p maixcam --toolchain-id default)
```

## 2. 准备 PnP 和 AprilTag

### OpenCV 4.9.0

SDK 提供基础 OpenCV，板上也使用系统自带的 4.9.0 基础库。MARK 位姿和航向还用到 `calib3d`、`features2d` 和 `flann`。团队的 `在+MaixCDK+中编译和使用PnP.7z` 包含 MaixCAM 用的三个 `.so.409`，头文件取自 OpenCV 4.9.0 源码。把 `archive` 改为实际文件路径，Windows D 盘在 WSL 下可通过 `/mnt/d` 访问。三个库会随 App 放进 `dl_lib/`。 [MARK 位姿实现](../pipeline/src/pose/estimation/pose_estimator.cpp#L77)

```bash
archive="$HOME/Downloads/在+MaixCDK+中编译和使用PnP.7z"
mkdir -p deps/{pnp,src,opencv/include,opencv/lib}
7z x "$archive" -odeps/pnp

curl -fL https://codeload.github.com/opencv/opencv/tar.gz/refs/tags/4.9.0 \
  -o deps/src/opencv-4.9.0.tar.gz
tar -xf deps/src/opencv-4.9.0.tar.gz -C deps/src \
  opencv-4.9.0/modules/{calib3d,features2d,flann}/include

for module in calib3d features2d flann; do
  cp -a "deps/src/opencv-4.9.0/modules/$module/include/opencv2" deps/opencv/include/
  so="libopencv_$module.so"
  cp "deps/pnp/$so.409" deps/opencv/lib/
  ln -sfn "$so.409" "deps/opencv/lib/$so"
done
```

### AprilTag 3.4.5

首版用空的 `tag.allowed_ids` 只运行 MARK 检测。管线仍链接 AprilTag，使用同一 MaixCAM 工具链编译静态库即可。 `--compile-no-warning-as-error` 让这版 GCC 的上游分配大小提示保留为警告。 [管线构造](../pipeline/src/pipeline/pipeline.cpp#L18) · [AprilTag 构建选项](https://github.com/AprilRobotics/apriltag/blob/v3.4.5/CMakeLists.txt)

```bash
toolchain="$MAIXCDK_PATH/dl/extracted/toolchains/maixcam"
cc="$toolchain/host-tools/gcc/riscv64-linux-musl-x86_64/bin/riscv64-unknown-linux-musl-gcc"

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

从仓库克隆时直接使用现成文件。手工创建时，把下面四份文件保存到板端工程。主组件通过 `PNX_VISION_DIR` 编译比赛仓库里的视觉 App 入口和依赖模块。 [板端工程仓库](https://github.com/shenghaotu81-droid/pnx-maixcam-app)

### `CMakeLists.txt`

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

手工新建工程时可用以下应用信息。已有部署工程沿用其 `app.yaml`，后续命令按该文件的 `id` 和 `version` 替换示例值。

```yaml
id: pnx_vision
name: PNX Vision
name[zh]: PNX 视觉
version: '0.1.0'
author: PNX Intramural Robot
desc: MARK detection, tracking, chassis commands and preview.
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

## 4. 准备配置并打包

首次从比赛仓库复制九份配置，再放入这台相机的标定和调试参数。 `pose.yaml` 引用同目录的 `calibration.yaml`，`tracking.yaml` 引用 `tracking_profile.yaml`。当前相机用 1440×1080 原图与 832×624 工作图，VPSS 双路 NV21，默认单缓冲。 [相机配置](../camera/config/camera.yaml) · [标定说明](resolution-change-impact.md#比赛标定的适用条件)

```bash
mkdir -p config
for module in camera adapter controller serial; do
  cp "$PNX_VISION_DIR/$module/config/$module.yaml" config/
done
cp "$PNX_VISION_DIR"/pipeline/config/{detector,pose,calibration,tracking,tracking_profile}.yaml config/
```

配置准备好后打包。安装包位于 `dist/<App ID>_v<版本号>.zip`，包内有 RISC-V musl 程序、九份配置和三个 OpenCV 补充库。

```bash
maixcdk release -p maixcam --toolchain-id default
```

## 5. 安装和首测

电脑与板子在同一局域网时，在板端应用商店扫描命令生成的二维码。也可以用 SCP 上传 ZIP 到板上的 `/root/`，再在板上执行 `app_store_cli install /root/pnx_vision_v0.1.0.zip`。 [Sipeed 安装说明](https://wiki.sipeed.com/maixpy/doc/zh/basic/app.html)

```bash
maixtool deploy --pkg dist/pnx_vision_v0.1.0.zip
```

当前入口读取 `/root/config`。装好后，首次在**板上的 SSH 终端**执行下列命令。如该目录已有板端参数，先保留已有标定，再按需复制。退出正在占用相机的应用，然后按 `app.yaml` 中的显示名称从启动器打开视觉 App。 [配置入口](../app/tools/app-test/main.cpp#L26)

```bash
mkdir -p /root/config
cp /maixapp/apps/pnx_vision/config/*.yaml /root/config/
```

- **视觉冒烟。** C 板可先不接线，MaixCAM 的 `/dev/ttyS1` 仍需能打开。观察画面、MARK 四角、`MEASURED` 和目标位置。此时指令速度为零，实测速度留空。
- **C 板联调。** UART1 的 A18 为 RX，A19 为 TX，交叉接收发并共地，默认 115200、8N1。首测先让轮子离地。C 板触发 Auto 后看 `0x0003` ACK、`0x0001` 指令与 `0x0014` 反馈，切回 Manual 或 Fault 后看零速。屏幕固定显示 `FOLLOW`，接管状态以串口为准。速度帧至少 20 Hz，控制侧超过 100 ms 未收包会清零。 [串口说明](../serial/README.md) · [协议 v0.5](../../protocol/Serial-Communication-Protocol-v0.5.md#5-规则)

点屏幕启动也会把标准错误写入入口定义的日志文件，下次启动会覆盖。App 点开就退时，可在板上通过 SSH 运行应用目录里的同名可执行文件，例如 `/maixapp/apps/pnx_vision/pnx_vision`。需要结束进程时可用 `killall pnx_vision`，命令中的名称使用实际 App ID。 [运行日志定义](../app/tools/app-test/main.cpp#L27)
