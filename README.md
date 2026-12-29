# pnx-intramural-robot

PNX 校内赛机器人整机软件：视觉（MaixCam）+ 电控（C 板）

**比赛已结束（2026-12-29）。** 本仓为最终状态归档。视觉正式版本 1.0.11，投放容差 x/y 各 0.10 m、航向 0.2 rad、相对速度上限 0.3 m/s、连续确认 3 帧；匀速移动投放稳定，随机移动换向时投放窗口会被骗、未解决。

## 目录

- [`vision/`](vision/README.md)：视觉——感知、跟踪、状态机、跟随投放，跑在 MaixCam 上
- [`control/`](control/README.md)：电控——电机、底盘、机构、RFID、遥控（C 板固件）
- [`protocol/`](protocol/README.md)：视觉与电控的接口规约（版本化），当前串口协议 v0.5
- [`docs/`](docs/README.md)：整机级文档，含校内赛规则手册各版本，最终版 V2.0.1

## 参与协作

见 [CONTRIBUTING.md](CONTRIBUTING.md)。
