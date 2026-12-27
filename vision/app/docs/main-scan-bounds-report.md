# 共用摆扫角度界与 1.0.10 打包

2026-12-28。进场锚定后至确认找到 MARK 之间的摆扫和 TAG 旋转搜索共用 `[-0.50, +0.50]` rad。视觉仓默认值、模板和部署仓把 `search_left_heading_rad` 从 −0.30 改为 −0.50 rad，右界保持 +0.50 rad。 [搜索设计](main-design.md#搜索与丢检) · [升级与回退](../../docs/maixcam-app-update.md)

TAG 右移超时进入全区后先左转。以 0.20 rad/s 从中心到左界约 2.5 s，原来约 1.5 s。全区两端间约 5.0 s。进场未锚定时仍按 2.5 s 的起扫时长计算方向，跟随丢 MARK 后仍按独立的 1.0 rad 扫角执行。实车在靠右处核对完整折返余量和重获表现。

- 主机测试 5/5 通过，覆盖开局换向、锚定后扫角、TAG 从两侧折返、横移超时先左转和断帧后续扫。
- MaixCDK 生成 `dist/pnx_vision_v1.0.10.zip`，8,952,177 字节。核对 RISC-V 程序、文件完整性及随包 YAML。与 1.0.9 的包比，主程序和版本清单更新，随包配置仅左界一项变化。保留 1.0.9 ZIP。
- 板上在 `/root/config/app.yaml` 设置 `search_left_heading_rad: -0.5` 与 `search_right_heading_rad: 0.5`，重启生效。

SHA-256 为 `96d859a52a6bdad10d13fdb1a1e5abd0c8e2035baf44a5db108809bda6ecb5ff`。
