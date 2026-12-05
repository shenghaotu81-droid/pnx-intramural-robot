# MaixCAM-Pro 部署 OpenCV 4.10 RVV

部署工程 v0.1.6 采用 App 私有的 OpenCV 4.10.0 RVV 0.7.1。换库后的持续检出实测为开显示 **21.90 Hz / 循环 P95 50.37 ms**。这次先采纳已验证的扫描收益，**25 Hz / 40 ms 仍是下一轮目标**。板端配置沿用双缓冲、30 fps 请求、工作图白阈 232 和原图白阈 175。 [实时采样汇总](data/maixcam-pro-opencv-rvv-live.csv)

## 同帧回归

- **板上区分版本收益和 RVV 收益。** 4.10 标量版和 RVV 版加载同套库，仅 `imgproc` 的轮廓扫描编译参数不同。35 对双 Y 的两级轮廓点列与顺序、检出、角点、位姿和跟踪输出一致。4.9 的实时记录已写完，随后在保存 PGM 时找不到编码器，回放也在首张 PGM 退出。 [板端等价对照](data/maixcam-pro-opencv-rvv-board-compare.txt)
- **补齐 4.9 对 4.10。** 在主机以 RISC-V 用户态仿真加载 MaixCDK 发版的 4.9 库和候选 4.10 标量库，给两边输入相同的双灰度帧。用直接读取 P5 字节的途径补跑板端样本，另跑作业、C3 和八段实地录像，共 **7409 帧**。作业 **1088/1676**、C3 **835/1356**、实地 **3811/4342**，两边逐帧检出、角点和两级轮廓签名一致，跟踪状态及事件一致。位姿浮点末位发生变化，最大平移差 **1.35×10⁻¹³ m**，最大旋转向量差 **2.11×10⁻¹² rad**。仿真用于核对输出，硬件兼容和耗时以实机采样为准。 [全量回放统计](data/maixcam-pro-opencv-rvv-replay.csv)

## 实机耗时

| 持续检出 | 4.9 新帧率 / 循环 P95 | 4.10 RVV 新帧率 / 循环 P95 |
| --- | ---: | ---: |
| 开显示 | 19.32 Hz / 56.76 ms | 21.90 Hz / 50.37 ms |
| 暂停显示提交 | 25.45 Hz / 46.59 ms | 28.69 Hz / 42.98 ms |

两段实时采样依次执行，目标投影面积有变化。12 对普通 MARK 历史双 Y 的同帧回放各跑三次，4.10 RVV 相对标量的工作轮廓耗时配对中位数少 **1.53 ms**，ROI 轮廓少 **0.13 ms**。在最慢的历史文字帧上，RVV 版工作轮廓花 **106.57 ms**，粗匹配花 **4.44 s**，其中邻接分组 **1.92 s**、四片搜索 **2.29 s**。换库后已完成候选排名的积分图优化。邻接分组和四片搜索作为文字压力备选。 [排名实施](maixcam-pro-layout-rank-integral.md) · [收尾依据](maixcam-pro-next-performance-plan.md#收尾依据) · [板测实时汇总](data/maixcam-pro-opencv-rvv-live.csv) · [同帧耗时](data/maixcam-pro-opencv-rvv-board-replay-ms.csv) · [第五轮后续方案](../board/round-5/maixcam-pro-board-profile-round5.md#实施顺序与验收)

## 构建和部署

部署仓的 `cmake/opencv/` 保存已验证的头文件、八个 MaixCAM musl 共享库及许可证。CMake 将依赖包展开到 `build/`，使用该 App 的组件注册 OpenCV，并清理以前打包留下的 `.so.409`。SDK 头文件与 C++ 运行库所用的 `__dso_handle` 弱符号在部署工程内声明。OpenCV 仍使用上游 4.10.0 源码，通过仓外构建参数只给 `contours_new.cpp` 加 RVV。 [构建参数与来源](maixcam-pro-poll-contour-move.md#构建唯一候选)

日常继续在 `pnx-maixcam-app` 执行 `maixcdk release -p maixcam --toolchain-id default`。安装包的 `dl_lib/` 包含八个 `.so.410`，固件上的 OpenCV 仍供其他应用使用。更新时继续使用板上的 `/root/config`。已用相同命令交叉构建并检查打包依赖闭包。仓内 OpenCV 依赖包 `opencv-4.10.0-maixcam-rvv.tar.gz` 的 SHA-256 为 `f9302f6c27d18df7f0bc90736258812bbf534e7818faa34b6085fdd3dba25664`。独立采样 App 已在板上实测，v0.1.6 正式 ZIP 的按图标启动、持续运行和 C 板联调留给下一次正常上板。 [版本更新](../../maixcam-app-update.md)

部署仓保留 `deps/`、`config/`、`build/`、`dist/` 的忽略规则，版本化保存 `cmake/opencv/` 里的头文件和库归档及许可证。上一版 ZIP 仍可直接安装。已用 `206f1b2` 的部署文件、当前视觉源码和原来的依赖在独立目录重建 4.9 包。重建包只链接 `.so.409`，包含三个补充库。原 v0.1.5、重建包和 v0.1.6 中的九份 YAML 逐字节一致。 [安装包校验](data/maixcam-pro-opencv-rvv-package-check.csv) · [回退步骤](../../maixcam-app-update.md#4-回退)
