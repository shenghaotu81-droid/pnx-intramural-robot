# 搜索重构、退让预测与 1.0.6 打包报告

2026-12-27。正式程序改为按丢失侧小范围慢摆，跟随和旋转重找时按法向接近速度提前退让。保留阶段转移、投放条件和跨搜索等待，沿用板端跟随、对正和后退参数。 [主程序设计](main-design.md) · [升级与回退](../../docs/maixcam-app-update.md)

| 仓库 | 基线 | 1.0.6 |
| --- | --- | --- |
| 视觉 | `7567c31` | [`0883dc7`](https://github.com/shenghaotu81-droid/pnx-intramural-robot/commit/0883dc7ad32434d34f20baf000508a2b12911626) |
| 部署 | `43c962e` | [`2adb9b8`](https://github.com/shenghaotu81-droid/pnx-maixcam-app/commit/2adb9b802abc06bb33ecb5938a60b88395535f01) |

## 搜索

- [动作库](../src/state_machine.cpp)每帧仍通过 SearchRotate 更新定位，直接返回 adapter 的扫描角速度。方向、范围和计时统一由 [Round](../src/round.cpp) 管理。开局未锚定先左转 2.5 s，之后每 5 s 换向。首次锚定即改用小范围摆扫。
- 进场开始摆扫前、跟随和 TAG 对正时，只用本帧实测更新侧别。取板端左右方位界的一半，φ 大于 0.125 rad 记左，小于 −0.16 rad 记右。中间取 MARK 表观横速方向，缺速度、零横速和 TAG 保持原侧。换轮及切到 TAG 清空侧别。摆扫期间闪检不换区。
- 左丢扫 [−0.3, 0] rad，右丢扫 [0, 0.5] rad。先朝丢失侧，界外先转向区内。满 8 s 延续扫向扩至 [−0.3, 0.5] rad，仍为 0.2 rad/s。无侧别和 TAG 横移超时直接扫全区，默认先右转。普通丢检连续 3 帧实测即可恢复。卡边沿用独立的 `edge_side`，还须连续回到 −0.32 < φ < 0.25 rad。
- **未锚定重找修正。** 原稿左丢先左转 1.5 s 再右转 3 s，会越过中心扫到右侧。改为从重找起点累计有方向的有效转动时间，乘速率求相对角。半区每段理想时长左 1.5 s、右 2.5 s。命令过期后停止累计，锚定后改用定位 θ。

## 近距预测

[主循环](../main.cpp)先平滑 Follow，再调用[近距投影](../src/limits.cpp)。法向 n = (cosθ, sinθ)，v 为轴限前命令，u 为本轮最后一条车速反馈，缺反馈时用上帧有效最终命令。定位未锚定或近距线关闭时跳过。

```text
v_n = max(v·n, u·n, 0)
d_pred = d − v_n × approach_lookahead_s
```

仅 FollowMark、SearchMark、ExitFollowTag、ExitSearchTag 用预测距离。严格低于近距线时，预留退速大小为增益乘距离差。再做轴限分配和原有的方位缩放，方位压停仍保留退速。进场、横移、对正和 Backup 只按当前 d 禁止继续靠近。切到 TAG 后首次定位校正前仍按 MARK 参照线判断。

板端 d 为 0.27 m、接近速度 0.30 m/s 时，预测距离 0.21 m，法向命令上限为 −0.015 m/s。接近速度恰好 0.25 m/s 时预测到 0.22 m，不触发。若命令本身从 0.249 增到 0.251 m/s，且车速更低，投影后的法向命令可从 0.249 跳到 −0.0003 m/s。保留原公式，未增加滞环或二次滤波。

## 板端配置迁移

先备份板上 `/root/config`，安装 1.0.6 后逐项合入以下三份配置，重启生效。安装包内的 [config](https://github.com/shenghaotu81-droid/pnx-maixcam-app/tree/2adb9b802abc06bb33ecb5938a60b88395535f01/config) 基于实车值。不要用视觉仓通用模板覆盖板端参数。

| 文件 | 更新内容 |
| --- | --- |
| `adapter.yaml` | 把调试时的 `scan_angular_velocity: 0` 改为 `0.2`。保留 0 会使开局不转 |
| `actions.yaml` | 删除 `search_rotate_min_heading`、`search_rotate_max_heading`。保留横移 −0.3 m/s、死区 0.15 rad |
| `app.yaml` | 删除 `search_rotate_timeout_s`、`fallback_scan_min_heading_rad`、`fallback_scan_max_heading_rad`、`fallback_scan_angular_velocity_radps`。核对下列首项并新增其余五项 |

```yaml
scan_flip_interval_s: 2.5
search_angular_velocity_radps: 0.2
search_left_heading_rad: -0.3
search_right_heading_rad: 0.5
search_half_zone_timeout_s: 8.0
approach_lookahead_s: 0.2
```

- 两项转速都设为 0 可关闭旋转搜索。只关退让预测时设 `approach_lookahead_s: 0`，保留当前距离投影和退让。`bearing_lookahead_s` 独立控制方位预测，设为 0 时按一帧预测。
- 保留横移 8 s、近距线 0.22 m、退让增益 1.5 /s。跟随、接近和后退目标 x 分别为 0.27、0.70、1.40 m。位置增益 1.0 / 2.5，前馈 0.1 / 0.7，航向增益 0.5。旧说明已同步到部署仓实车基线。
- 1.0.5 安装包早于 `43c962e` 的板端参数回存。回退时重装原包并恢复升级前的配置备份，避免原程序缺少旧键后启用默认大角度搜索。

## 验证与交付

- Linux Release 开启 `-Wall -Wextra -Wpedantic -Werror`。[应用层](../tests/README.md) CTest 4/4、[适配层](../../adapter/tests/README.md) 2/2 通过。主程序 14 组覆盖 28 项参数、实测侧别、卡边重获、TAG 两条搜索路径、半区扩界、10 Hz 和 30 Hz 相对计时、预测阈值、阶段范围与退速保留。动作库 10 组包含扫描转速透传及定位积分。
- 主机另用生产加载器读取包内三份配置。固定种子 106 抽查 10 万组输入，核对法向上限、切向保留、两轴速度以及缩放后退速。其中 5,147 组当前距离未越线、预测距离已越线。
- MaixCDK Release 生成 `dist/pnx_vision_v1.0.6.zip`，8,936,954 字节。ZIP 完整性、发布记录、RISC-V 可执行文件、13 份配置通过核对。相对部署基线只更新三份运行配置中的搜索项和退让预测。44 个运行库文件和 7 份许可与 1.0.5 相同，原包校验值不变。

```text
SHA-256  3ef15fb64124c1af44002b91aca1dfb296c78d7f128d0fb460466edeb4bee21f
```

本次未上板。重找缩小了靠墙扫转范围，实际折返仍受采样、定位和制动影响。若 MARK 已换向，原侧半区可能延后重获。实车先核对靠墙余量、闪检和重获时间，再固定方位前瞻，对照距离预测 0 与 0.2 s 时的截断、临界点顿挫和投放落点。 [联调清单](../../docs/maixcam-app-next-steps.md)
