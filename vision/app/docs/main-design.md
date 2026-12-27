# 正式主程序设计

本文约定主程序的行为和文件分工。跟随与搜索的首版调整见[设计](main-follow-revision.md)和[实施报告](main-follow-implementation-report.md)。1.0.6 的迁移和验证见[搜索重构与退让预测报告](main-search-recovery-report.md)。1.0.8 的直行和参数调整见[实施报告](main-enter-drive-report.md)。1.0.9 的有界重找和 RFID 重试见[实施报告](main-match-report.md)。1.0.10 的共用摆扫界见[实施报告](main-scan-bounds-report.md)。[联调条件](#联调条件)中列出的电控约定、场地尺寸和实车效果仍待核实。

[逐帧顺序](#逐帧顺序) · [阶段转移](#阶段转移) · [投放](#投放) · [速度限制](#速度限制) · [逐轮日志](#逐轮日志) · [异常处理](#异常处理) · [文件与构建](#文件与构建) · [主程序配置](#主程序配置) · [实施报告](main-implementation-report.md) · [测试报告](main-test-report.md)

## 分工

一轮 Auto 携带一颗矿石。按配置直行、找 MARK、跟随并投放，收到本轮 `Delivered` 后对正，向右找出口 TAG，跟随、对正、后退扫 RFID。自动期 1 分钟和结束 RFID 都由电控处理，视觉等电控切回 Manual，不自行恢复手动。下一轮从入口重新开始。[规则手册 V2.0.1](../../../docs/PnX校内赛规则手册_V2.0.1.pdf) §3.3.1、§3.3.4

- main 组装组件，处理模式、事件和动作确认，选择检测目标和动作，判断投放窗口，限制最终速度，按需显示。每帧最多开一路检测。进场到投放后对正只开 MARK，之后只开 TAG。现有板测 MARK 约 23–24 Hz，双开约 10 Hz。
- [动作库](../README.md#动作库)维护两路新鲜度、共用航向滤波和定位 θ、d。每个有效的自动控制帧调用一次 `update(input)` 和一次 `tick(action, target)`。切换目标保留 θ，主程序的近距保护沿用原参照线至新目标首次校正。RFID 对位另取 TAG 的二维位置。
- [串口库](../../serial/README.md#行为)收发消息、确认模式和事件、去重、重发动作。[速度发送线程](../README.md#速度发送线程)每 33 ms 取最新指令发一次。速度置零用 `set_velocity`，不用动作 `Stop`，不停止发送线程。
- 机爪能否执行投放由电控门控，视觉根据事件和相对运动选时机。正式入口可按轮记录[逐帧调参数据](#逐轮日志)。原跟随工具继续用于[调参和导出曲线](follow-log-report.md)。

## 逐帧顺序

1. **先收串口。** 启动默认 Manual、零速、不可投。每轮按接收顺序调用 `poll()` 至空，处理模式、事件、ACK、失败和车速反馈。先处理会取消待重发动作的消息，再调 `link.update()`。它产生的 `ActionFailed` 由下次轮询交付。读帧失败也要继续轮询。
2. **处理换轮。** Manual、Fault 均按当前阶段的目标继续单路检测，启动默认找 MARK。观测只供调试显示，不更新动作库、不推进阶段、不投放，持续发零速。只有非 Auto → Auto 的边沿触发[换轮复位](../README.md#换轮)。先把发送速度和回退命令清零，复位管线和动作库，清两路缓存、计数、计时、丢失侧、扫描方向和投放状态，恢复不可投，从进场直行或找 MARK 开始，重新取帧。连续 Auto 不重置。同批消息中的 Manual → Auto 也要按顺序处理，复位后收到的本轮事件要保留。
3. **取本帧观测。** 应用已确定的阶段和检测开关，再读帧。进场直行期间跳过管线，其余阶段调用 `pipeline.process()`。开关在下次处理时生效，[管线复位](../../pipeline/README.md#换轮复位)保留开关。切轮或切目标不复用旧图和旧观测。处理后、第二次串口轮询前读取一次角速度。模式或事件变化在发投放或更新速度前处理，退出 Auto 立即置零，跨轮时图像和角速度一起丢弃。
4. **计算本帧动作。** 进场直行直接用配置的 vx，令 vy 为零，用本轮初始朝向和陀螺积分算 ω，速度仍受轴限。该阶段不走动作库，命令有效期不晚于直行截止时刻。其余阶段组装 [Input](../include/actions_types.hpp)，未运行的目标留空。平移速度取两次轮询中的最后一条 `0x0014`，缺反馈用上一帧有效命令。角速度依次取本帧陀螺、本轮最后一条 `0x0014` 的 ω 和上一帧有效命令。命令回退过期取零。定位、逐轮里程、保角、前馈补偿和方位预测使用同一份输入角速度。时戳统一用单调微秒。先 `update`，按新鲜度、计时和投放状态选择本帧动作，再 `tick`。只有 `tick` 才会校正或推算本帧 θ、d。
5. **用本帧结果做判断。** 读取更新后的定位、位置和速度，判断投放窗口及阶段到达条件。投放窗口满帧时当帧发一次投放。靠连续帧确认的阶段转移在下一帧执行，本帧不重复 `tick`。非 Auto 优先于所有自动动作，本轮 `Delivered` 优先于投放等待、重试和丢检搜索。
6. **下发与显示。** 记录实测侧别，根据搜索方式确定扫描角速度。先平滑 Follow，按阶段预测距离并分出法向退速，再按轴限和实测 Follow 方位限制缩放剩余运动。确认卡边时本帧仍可退让，下一帧执行对应搜索。更新发送线程，保存同一份最终命令。开启日志时再交付本帧快照。启用显示时最后调用 `show()`，显示该帧实际执行的阶段和命令。

启动后发送线程先发零速，车体静止时校准陀螺一次。打开配置、初始化或校准失败时记录原因，当前进程使用电控反馈和命令回退。成功启动后 I2C 缺测只影响本帧。Auto 换轮保留本次启动的零偏。 [陀螺库接口与设置](../../gyro/README.md)

## 观测与连续确认

- **MARK。** G4 用 MARK 来源和跟踪 profile。位置、可选表观速度取 G4，姿态取 G2。本帧只有一个可用 MARK 位姿估计、G4 为 `Measured`，且最近量测的帧号和时戳与该估计及当前图像一致，才认作本帧实测。多候选无法确认对应关系时不随便取第一条姿态配轨迹。
- **预测。** [G4](../../pipeline/src/tracking/lifecycle/target_tracker.cpp) 在 `COAST` 时继续给出预测位置和可用的表观速度，供 Follow 使用。预测帧不填新姿态和新 `stamp_us`，不刷新新鲜度，不计入找到目标的确认帧，投放窗口连续计数清零。
- **TAG。** 场上只有一个出口 TAG，`pose.yaml` 的 `tag.allowed_ids` 只配实测出口 ID。沿用管线过滤，使用本帧唯一的 AprilTag 米制位姿。只有角点、无有效 `estimate_` 或有多个有效候选时不算找到。不使用 MARK 轨迹，也不给 TAG 填表观速度。退出对正后保存最近一次 TAG 的二维位置，用于 RFID 对位时的短时缺测推算。跟随时丢检当帧停止位置跟随，有 θ 继续控航向。已锚定且过近时仍可按推算距离退让。
- **计数。** 只对不同的有效帧计数。同一条件连续满足 `settle_frames` 帧才确认，投放单独用 `deliver_settle_frames`。条件不成立、断帧、换目标、换阶段或换轮时清相应计数。23 Hz 下 3 帧和 5 帧各占约 130 ms 和 220 ms 的处理周期，帧率变化时实际时长随之变化。超时另用单调时钟。

## 阶段转移

| 阶段 | 本帧动作和目标 | 转移条件 |
| --- | --- | --- |
| 进场直行 | 主程序给定 vx，陀螺保角 | 每轮 Auto 可先盲行一段。两项配置均为正才进入，从 Auto 边沿计时，到期切扫描。Manual 或 Fault 当即置零，重进 Auto 重新计时 |
| 进场找 MARK | SearchRotate，MARK | 未锚定按时间往返，锚定后按记录侧别小范围摆扫。实测连续确认后进跟随 |
| 跟随 MARK | Follow，MARK | 丢检后按预测继续跟随，新鲜度到期或确认卡边则转旋转找 MARK。收到本轮 Delivered 优先转退出对正 MARK |
| 旋转重找 MARK | MARK，按丢失侧转到界 | 连续重获回 Follow，否则到界后回正 |
| MARK 回正 | MARK，向搜索参考朝向转 | 连续重获回 Follow。回正后横扫，堵转超过旋转预算则转退出找 TAG |
| MARK 横扫 | MARK，保角横移到丢失侧再返回 | 连续重获回 Follow。扫完未重获则转退出右移找 TAG，取消待重发的投放 |
| 退出对正 MARK | Align，MARK | 保持 MARK 检测。已有 θ 且动作连续返回零速后切 TAG，开始平移。无独立超时 |
| 右移找 TAG | SearchLateral，TAG | 实测连续确认后跟随 TAG。平移超时转旋转找 TAG，本轮不再横移搜索 |
| 旋转找 TAG | SearchRotate，TAG | 横移超时直接扫全区，先左转。跟随或对正丢检按侧别重找。实测连续确认后跟随 TAG，卡边还须回到方位界内 |
| 跟随 TAG | Follow，TAG | 位置连续到位后进对正 TAG。丢失超时或确认卡边则转旋转找 TAG |
| 对正 TAG | Align，TAG | 本帧位置到位、已有 θ 且动作返回零速，三项同时连续成立后进 Backup。位置超差回跟随，缺测清计数，丢失超时转旋转找 TAG |
| 对位与重试 RFID | TAG 二维位置 P 环，陀螺保角 | 到读卡中心停 0.5 s，未切出 Auto 则前后和左右轮流往返。电控切出 Auto 时置零 |

### 搜索与丢检

[主程序](../src/round.cpp)管理搜索方向、角度界和计时。每帧仍调用一次 SearchRotate 更新定位。左转为正，θ 随左转减小。两项转速都设为 0 可关闭旋转搜索，仍处理实测、连续确认和近距退让。

1. **开局。** 只有未锚定的 `EnterSearchMark` 使用 [adapter.yaml](../../adapter/config/adapter.yaml) 的 `scan_angular_velocity`，默认 +0.2 rad/s。先左转 T = 2.5 s，之后每 2T 换向，理想范围为起点左右各 0.5 rad。首次锚定即改用小范围摆扫，即使还未连续确认也不再回开局。
2. **丢失侧。** 进场开始摆扫前、跟随两种目标及对正 TAG 时，只用实测更新 `last_side`。φ 超过左界一半记左，低于负的右界幅度一半记右。中心区取 MARK 表观横速的正负，缺速度、零横速和 TAG 保持原侧。预测帧不改侧别。换轮或切到 TAG 时清空。开始摆扫后固定此次侧别，闪检不换区。TAG 和进场锚定后尚未确认实测的帧共用左 [−0.50, 0] rad、右 [0, 0.50] rad 的角度界。
3. **开局和 TAG 全区摆扫。** 从小范围摆扫首帧起满 8 s，放开中心界，延续当前方向扫 [−0.50, 0.50] rad。无侧别直接扫全区。TAG 右移超时先左转，其余无侧别的全区搜索默认先右转，角度界优先。半区和全区共用 `search_angular_velocity_radps` 的绝对值，默认 0.2 rad/s，扩区不加速。

未锚定 TAG 重找以起点为相对零点，累计带方向的命令有效时间乘扫速，按同一组边界换向。以 0.20 rad/s 扫转时，半区每段约 2.5 s，全区两端间约 5.0 s。过期后的停车不计转角。锚定后直接使用定位 θ。采样间隔、实际转速和惯性会影响折返位置。

- **跟随 MARK 丢失后。** 取本次搜索开始的 MARK 法向作为转正参考，未锚定时用进入 Auto 的朝向。卡边先用已记录的卡边侧，否则用最近丢失侧，无侧别先右。先按 0.2 rad/s 向该侧扫 1.0 rad，再回正，以 0.30 m/s 保角向丢失侧横移 1.42 m 并返回横扫起点。全程继续检测 MARK。旋转用陀螺积分判到界，单段预算为名义转角时间加 2 s。横扫用反馈位移，单程至多两倍名义用时。未重获就向右找 TAG。开局和 TAG 搜索不使用此流程。
- **卡边重找。** Follow 连续 `settle_frames` 帧有实测、目标已贴边或越界、方位约束将退让以外的非零运动压到零且未到位，下一帧转对应的旋转搜索。MARK 到位取投放的几何和速度条件，TAG 位置到位优先转 Align。卡边与普通丢检共用搜索动作。`edge_side` 用于确定 MARK 扫向和重获门槛，普通丢检连续实测即可，卡边须连续实测且严格回到方位界内（板端 −0.32 < φ < 0.25 rad）。MARK 重找保留投放等待。[限速与退让](#速度限制)
- 跟随 MARK 使用 `follow_target_position`，边走边对。丢检后用 G4 预测位置继续 Follow，恢复实测后按本帧量测更新跟随。若 `freshness(Mark) >= mark_freshness_timeout_s`，当帧直接切 SearchRotate，等 ACK 或 Delivered 时也一样。时限默认 2 s，板端 1.5 s，按实车遮挡和换向表现调整。
- TAG 丢失超过 0.5 s 才转搜索。跟随位置以 `approach_target_position` 为准，x、y 误差绝对值分别不超过退出容差。跟随阶段不判角度。对正时车体系位置会随旋转改变，进 Backup 前仍要确认位置。两次 Align 都检查动作原始输出，不能把未锚定时或外部保护产生的零速算成对正。
- 退出只向右找一次，速度取 [动作配置](../config/actions.yaml) 的 `search_lateral_velocity`。默认 −0.1 m/s、6 s，理想平移 0.6 m。板端为 −0.40 m/s、8 s。找不到时留在旋转搜索，接受等到自动期结束。
- 正式入口用 `backup_target_position` 的两轴作为读卡中心，部署值为 `[1.27, 0.09]` m。沿用位置 P 增益，固定 TAG 无前馈，航向锁在对正完成时的陀螺积分角。TAG 短时缺测以同一目标的最近实测位置和本轮里程推算。两轴到中心 ±0.02 m 就停 0.5 s。未切出 Auto 时先后退、前进过中心、回中，再右移、左移过中心、回中。两轴幅度分别取配置，默认各 ±0.15 m。循环至电控切出 Auto。

## 投放

### 窗口

只在跟随 MARK 且处于等窗口状态时累计。本帧 MARK 实测是取数前提，`freshness` 不另设投放阈值。下列条件必须同时满足。

1. `target_position(Mark)` 相对 `follow_target_position` 的 x、y 误差绝对值各自不超过投放容差。
2. 本帧有 θ，和 `follow_target_heading` 的差包到 [−π, π] 后，绝对值不超过航向容差。
3. `target_velocity(Mark)` 有值，车体系表观速度模长严格小于阈值。保留自车转动分量，不做前馈补偿，不限制 MARK 的绝对速度。
4. 本轮当前事件为 `Deliverable`。初始不可投，收到 `CannotDeliver` 后须等新的 `Deliverable`。

部署仓 1.0.9 实车基线以 `[0.27, 0.05]` m 为目标，x ±0.05 m、y ±0.04 m，航向 ±0.2 rad，表观速度模长严格小于 0.25 m/s，连续 3 帧。视觉仓通用模板见[配置清单](#主程序配置)。

先用 `follow_target_position` 吸收静态落点偏差，动态偏差先调相对速度阈值和容差。实测指令到开爪、矿石落下的时间和偏差后再评估落点预测。

### 投放子状态

投放等待和 MARK 动作分开维护。Follow 与 SearchRotate 互切时清空投放窗口连续计数，保留待确认动作、投放等待状态和已经开始的计时。搜索期间继续处理 ACK、事件和超时，只有回到 Follow 且处于等窗口状态才重新累计投放帧数。

| 状态 | 处理 |
| --- | --- |
| 等窗口 | 连续满足配置帧数（默认 5 帧，板端 3 帧）时调用一次 `send_action(Deliver)`。发送成功才进入等 ACK，清窗口计数 |
| 等 ACK | 串口库用原序号重发，默认间隔 50 ms、最多 3 次，由 `update()` 驱动。收到 `ActionAcked` 后开始等 Delivered，收到 `ActionFailed` 回等窗口 |
| 等 Delivered | 不重复投放。计时从收到 ACK 开始，默认 3 s 超时回等窗口。ACK 仅说明收到了指令，超时不代表投放完成 |

- 本轮 `Delivered` 一旦到达就结束投放，优先进入退出段，包括早于 ACK、晚于超时或已经转回搜索的情况。退出段不再接受投放状态转移，重复事件不能重启退出流程。
- `CannotDeliver` 终止本次等待，清计数并置不可投。切出 Auto、收到 `CannotDeliver` 或 `Delivered` 时，先取消仍待确认的投放，再驱动串口重发。迟到的 ACK 或失败不能使已结束的等待重新生效。
- **失败后重新找窗口。** `ActionFailed` 只说明未收到 ACK。发送失败或等待超时后，仍有效的 `Deliverable` 可以沿用，计数清零。即使条件一直成立，也要重新数满投放帧数才再发。无需等待窗口先消失或电控再报一次可投。重新调用 `send_action` 会使用新序号，[协议 v0.5](../../../protocol/Serial-Communication-Protocol-v0.5.md#5-规则) 的同序号去重无法覆盖。启用这种重试前须与电控确认重复命令不重启动作，视觉不另设防重状态。

### 取消待确认动作

[Serial](../../serial/README.md#行为) 同时只跟踪一个待确认动作。main 处理上述取消条件时调用 `link.cancel_pending_action()`，继续轮询至空，再调 `link.update()`。取消只停止本地等待和重发，无待确认动作时无操作。已发指令无法撤回，模式、事件、反馈和已排队的失败消息照常交付。main 只在等 ACK 时处理本次投放的确认或失败。[串口回归报告](../../serial/docs/action-cancel-report.md)

## 速度限制

1. **平滑 Follow。** 有位置且原动作非全零时，对 vx、vy、ω 用同一个一阶滤波系数。历史取上一帧实际下发的最终命令。切动作、换目标、缺位置、整车零速、过期和换轮从零起滤。
2. **预测距离并分出法向退速。** 已锚定且 `min_distance_m > 0` 时，取 n = (cosθ, sinθ)，靠近为正。四个主动退让阶段取平滑后、限速前的命令 v 和本轮车速 u，算 `d_pred = d − max(v·n, u·n, 0) × approach_lookahead_s`。车速与定位共用反馈，缺反馈取上一帧有效最终命令。其他阶段直接取当前 d。仅当判断距离严格小于阈值时，预留退速 `−增益 × (min_distance_m − d_pred) × n`，保留切向、超过预留量的退速和角速度。未触发时原动作直接进入限速。
3. **按轴限分配余量。** 先将预留退速按相同比例限制在两轴上限内，再按剩余运动的方向计算两轴可用余量，用同一系数缩放剩余的 vx、vy、ω。没有退让时仍按原来的三量统一限速。
4. **预测方位。** 实测 Follow 用限速后的退速和剩余运动预测方位。MARK 的表观速度用实际车速补偿，TAG 视为静止。退速和目标运动固定，按左右方位界同比缩放剩余三量。若两界无法同时满足，取预测越界量最小的系数。MARK 缺速度、预测帧、无有效方位或任一方位界非正时跳过此步。

`FollowMark`、`ExitFollowTag`、`ExitSearchTag` 的退让增益取 `approach_recovery_gain`，默认 1.5 /s。进场搜索、MARK 旋转重找和横扫、退出横移、对正及 RFID 对位与重试的退让增益为零，近距时只禁止继续靠近。投放窗口和阶段转移条件不变。退让沿用 [tick 后的定位](../src/state_machine.cpp)，缺测时用推算的 d。TAG 首次定位校正前按 MARK 参照线处理，校正后切到 TAG 参照线。横移和 Backup 的法向投影仍可能产生另一轴速度。

`approach_lookahead_s` 默认 0.2 s，0 恢复 1.0.5 的当前距离判断。增益为 0 仍在预计越线时禁止靠近。板上用 0.30 s 和近距线 0.22 m。d 为 0.27 m、接近速度为 0.3 m/s 时，预测到 0.18 m，预留 0.06 m/s 退速。阈值附近可能交替前进和制动。

`bearing_lookahead_s` 只用于方位预测。初值 0.2 s，调大更早限制可能出画的运动，也可能拖慢回追。设为 0 时按相邻有效帧的视觉时戳取一帧，首帧、命令过期或没有正间隔时取 1/23 s。低通仍按帧周期计算。最终命令由预留退速加缩放后的剩余运动组成，发送、显示和下一帧的命令回退共用这一值。 [公式与验证](main-bearing-lookahead-report.md)

## 逐轮日志

板上 `/root/config/app.yaml` 的 `log_enabled` 为 0 时关闭，非零开启。代码和通用模板默认关闭。部署仓按实车调试需要设为 1。开关独立于显示，启动时读取。比赛前关闭。 [导出方法](../README.md#auto-逐轮日志) · [实施与回归](main-auto-log-report.md)

[AutoLog](../src/auto_log.hpp) 在启动时保存 12 份正式配置原文。每轮 Auto 的 CSV 以 `#` 注释写版本、本地开始时间和配置，单份快照读不到标为 missing。非 Auto 不记录帧。检测结果只取当前目标，不保存图像或原始串口包。后台线程按顺序写入 `/root/logs/`，每约 1 s 和离开 Auto 时执行 `fflush`、`fsync`。断电可能丢失尚未落盘的数据，无法保证只丢一秒。队列满或文件失败会停本轮日志，后续轮次重新尝试。

### 字段口径

[列定义](../src/auto_log.cpp)中的位置用 m，角度用 rad，速度用 m/s 或 rad/s，角点和重投影误差用原图像素。缺失为 `nan`，实测零保留 0。布尔用 0/1。以下各组共用同一张表。

| 分组 | 记录口径 |
| --- | --- |
| 帧与阶段 | `time_us` 为提交最终命令或记录事件的单调微秒。`frame_us` 为相机接收时刻，`dt_s` 为相邻帧时间差，首帧为空。`stage` 取当帧执行阶段。直行记 `ENTER_DRIVE_MARK`，`action=nan`，到期事件原因为 `DriveElapsed`。`expired` 表示本帧判断时上一条命令的有效期已过。首次启动为 1，换轮清零命令与过期判断独立 |
| 检测与定位 | `detections`、`diagnostics`、`u0,v0` 到 `u3,v3`、`area_px2`、`pose_reason`、旋转向量和相机系平移、`rmse_px`。优先取所选位姿，否则仅在唯一检测时留原始值。MARK 对照 `track`、`nis` 和 `track_events`，多条诊断用竖线分隔。只有 `measured=1` 满足主程序实测资格，Coasting 是预测 |
| 状态 | `x,y,rel_vx,rel_vy,phi` 为车体系观测，`yaw` 为滤波前量测。`yaw_result` 区分 Accepted、Rejected、Skipped 和缺测。定位 `theta,d` 可来自积分，`anchored` 表示已有定位，`d_valid` 表示距离已校正到当前目标 |
| 车速 | `gyro_omega` 是扣零偏、乘 scale 后的库读数。`car_vx,car_vy,car_omega` 是本帧实际输入，`omega_source` 为 gyro、feedback 或 command。`feedback_*` 只取本轮两次轮询的最后一条反馈，年龄从主线程取出到控制判断，缺包不跨帧沿用 |
| 控制链 | `goal_*` 和当前减期望的误差，航向包角。横移记保持角，对正 TAG 记复核位置，RFID 对位用两轴 TAG 实测或位移推算。依次看 `tick_*`、搜索覆盖后 `scan_omega`、`smooth_*`、投影剩余 `motion_*` 和预留 `recovery_*`、轴限后合量 `limited_*`、`bearing_scale` 及 `cmd_*`。最终命令只代表交给发送线程的值 |
| 投放 | `FOLLOW_MARK` 逐项独立判定。缺输入时该项为空，窗口不成立。`window` 还要求本帧实测、可投且 `delivery_before=WaitWindow`。`window_frames` 取本拍累计、首发清零前的值，`delivery_after` 是本次判定后的状态。其他阶段保留投放子状态，不计窗口 |
| 搜索与退让 | `search_zone` 为 Opening、Half、Full、Lateral 或 None。`sweep_s` 在首次进入小范围时重新计时，半区扩全区不重置。结合 `last_side,edge_side,edge_stop,settled_before` 看扫向和确认前计数。`normal_cmd,normal_actual` 带符号，靠近为正。`d_pred` 是投影实际判断距离，非主动阶段用当前 d。`retreat` 是轴限前预留量，`active_recovery` 表示阶段允许主动退让。 `odom_yaw` 是本轮相对起始车头角，`rfid_leg` 记录对位、停车及每段重试 |

事件行共用前六列，其他列写 `nan`。`Mode`、`Stage` 的 `from,to` 给出前后状态，阶段原因记录丢检、横移超时、卡边、连续确认、位置超差或投放完成。事件 1、2、3 分别记 Deliverable、CannotDeliver、Delivered。另记 Deliver 首发成功、DeliverSendFailed 首发异常、ActionAcked、ActionFailed、DeliveredTimeout、FrameFailed 和 DisplayFailed。独立事件按主线程处理顺序写入，首发事件在本帧速度提交之前，连续确认切换记录在帧行之后。

## 异常处理

自动期内，一帧没找到、暂时不可投或本次尝试失败，只影响当前判断和相应计数。下一帧继续尝试，能恢复的情况不锁死、不要求人工重新进入 Auto。失去图像后置零也保留恢复路径。仅在进入新一轮时做整轮复位。

- 标准错误追加到 `/root/app.log`。启动时配置打不开、相机或串口等必要组件初始化失败，外层捕获异常、记原因并退出。运行时单帧失败仍重试。只在逐轮日志开启时记录失败事件。
- 取不到图像或本轮未能产生有效控制结果时，不拿旧图重复调用动作库，不增加连续确认计数。短时保持上次命令，超过 `camera_failure_timeout_s` 后发全零，禁止无图转动。阶段保留，正常有图但找不到目标时仍按搜索策略处理。
- [相机取帧](../../camera/src/camera.cpp)对两个通道分别调用阻塞读取，单次等待参数为 1000 ms。主程序调用 `set_velocity(velocity, valid_until)`，速度和单调时钟截止时刻在同一把锁内更新。[发送线程](../src/speed_sender.cpp)每拍取值时检查期限，到期后的首拍起给回调零速。重复发送不刷新期限。无反馈时主程序也按同一时刻将回退速度置零。
- 无图期间只要主循环能运行就继续处理串口，模式、投放事件和 ACK 仍生效。恢复后按当前模式、阶段、实际经过时间和实测新鲜度重新判断，不因相机故障做换轮复位。动作库和本轮里程的积分步长均最多 0.2 s，长时间中断后需靠新量测纠正。显示失败不重复执行已经完成的控制或投放。

## 文件与构建

下表均相对 `vision/app/`。流程保留在 main，纯计算单独测试，不增加流程类。

| 文件 | 职责 |
| --- | --- |
| `main.cpp` | 正式入口。组装、串口、阶段转移、投放子状态、计时、速度下发和显示。发布本帧最终速度，传递最新观测与定位给阶段判断 |
| `include/deliver_window.hpp`、`src/deliver_window.cpp` | 纯函数返回位置、航向和速度的独立判断。Round 合入实测资格、可投标志、等待状态并计数 |
| `include/limits.hpp`、`src/limits.cpp` | 速度平滑、法向退让、两轴限速和方位预测 |
| `src/round.hpp`、`src/round.cpp` | 轮次状态、扫描方向及阶段转移，供正式入口和主机测试共用 |
| `include/app_config.hpp`、`include/app_config_loader.hpp`、`src/app_config_loader.cpp`、`config/app.yaml` | 主程序参数和加载器，沿用 [动作配置](../src/actions_config_loader.cpp) 写法 |
| `src/auto_log.hpp`、`src/auto_log.cpp` | 本帧快照、事件队列、配置快照和按轮写盘 |
| `tests/` | 独立主机测试，覆盖配置、窗口、限幅、搜索与阶段确认。串口时序见首版回放 |

- 主程序组件编入 [app 目标](../CMakeLists.txt)。正式入口放在 `src/` 外，避开部署仓现有的 `app/src/*.cpp` 收集规则。视觉顶层才加可执行目标 `main`，独立构建保留 CTest，不引入相机和显示的板端依赖。
- [显示](../../display/README.md#输入)开启时才构造 Display，显示阶段、窗口状态、最终速度、可用反馈和当前目标观测。阶段文字如 `FOLLOW_MARK WINDOW`、`FOLLOW_MARK -`、`EXIT_SEARCH_TAG`。关闭时不构造、不推屏。
- [跟随工具](../tools/app-test/README.md#构建)保留原 CMake 目标，也可在工具目录独立打包。通过 `PNX_DEPLOY_DIR` 复用部署仓 OpenCV 组件、SDK 兼容头和 AprilTag 依赖，保留原应用 ID，随包带运行所需共享库和许可，直接读板上已有配置。[骨架与构建验证](main-skeleton-report.md)
- 部署仓编译 [main.cpp](../main.cpp)，正式应用 `pnx_vision`（PNX 视觉）在 1.0.2 接入陀螺库。打包清单 `app.yaml` 和运行参数 `config/app.yaml` 分开。两应用可共存，沿用板上 `/root/config` 的各库参数。[测试与打包报告](main-test-report.md) · [升级步骤](../../docs/maixcam-app-update.md)

## 主程序配置

运行时从 `/root/config/app.yaml` 读取。[加载器](../src/app_config_loader.cpp)沿用 OpenCV FileStorage，缺项保留 [AppConfig](../include/app_config.hpp) 默认值，文件打不开抛 `std::runtime_error` 并带路径。[配置模板](../config/app.yaml)按用途分组注释，键平铺。开关用整数 1/0，避免 OpenCV 把文本 `false` 作为字符串读入。动作参数、目标位置、控制增益和串口重试参数继续使用各自的 YAML。

```yaml
%YAML:1.0
---
# 显示。1 调试时推屏，0 比赛时关闭以减少开销。
display_enabled: 1
# 每轮 Auto 记录一份 CSV 到 /root/logs。0 关闭，非零开启，比赛时关闭。
log_enabled: 0

# 连续确认。帧数越大越稳，切换越慢，短暂投放机会也越容易错过。
# 找到目标、卡边、TAG 位置到位、对正
settle_frames: 3
# 投放窗口，独立计数
deliver_settle_frames: 5

# 进场直行速度，m/s。0 跳过直行，直接扫描。
enter_drive_speed_mps: 0.0
# 进场直行时长，s。0 跳过直行，直接扫描。
enter_drive_time_s: 0.0

# 开局未锚定时先转 T 秒，之后每 2T 秒换向。越大扫得越宽，0 不换向。
scan_flip_interval_s: 2.5
# 丢 MARK 单侧扫角、横扫单程距离和速率
mark_search_sweep_rad: 1.0
mark_search_distance_m: 1.42
mark_search_speed_mps: 0.3
# RFID 前后和左右重试的单侧幅度
rfid_retry_x_m: 0.15
rfid_retry_y_m: 0.15
# 锚定后及丢检重找的转速，rad/s。取绝对值，越大扫得越快，0 停转。
search_angular_velocity_radps: 0.2
# 摆扫左界，rad。越小越靠左，0 到中心为止。
search_left_heading_rad: -0.5
# 摆扫右界，rad。越大越靠右，0 到中心为止。
search_right_heading_rad: 0.5
# 半区摆扫时限，s。越大在丢失侧停留越久，0 直接扫全区。
search_half_zone_timeout_s: 8.0
# 有效控制命令最长保留秒数。过短易因卡帧停车，过长会延长失去图像后的运动。
camera_failure_timeout_s: 0.5

# 跟随丢检。从各自最后一次实测算起，单位为秒。
# MARK 预测跟随到期转搜索。调大能容忍更长遮挡，也更依赖外推，待实车调。
mark_freshness_timeout_s: 2.0
# TAG 转搜索的时限，缺位置当帧停止位置跟随，过近时仍可退让。
tag_freshness_timeout_s: 0.5

# 投放窗口。位置和航向容差越大越容易投，也允许更大的落点偏差。
# 纵向位置误差，m
deliver_tolerance_x_m: 0.04
# 横向位置误差，m
deliver_tolerance_y_m: 0.03
# 航向误差，rad
deliver_heading_tolerance_rad: 0.15
# 表观速度模长上限，m/s，调大易在换向时误投
deliver_relative_speed_max_mps: 0.1
# ACK 后等完成事件的秒数，过短易提前重试
delivered_timeout_s: 3.0

# 退出。平移时间越长，向右走得越远。到位容差越小，对位越慢。
# 退出平移找 TAG 的时间上限，s
exit_search_timeout_s: 6.0
# TAG 纵向位置容差，m
exit_tolerance_x_m: 0.04
# TAG 横向位置容差，m
exit_tolerance_y_m: 0.03

# Follow 速度低通时间常数，s。越大越平滑，换向越慢，0 直通。
speed_filter_tau_s: 0.1
# 近距法向投影阈值，m。增大后更早限制靠近，0 关闭。
min_distance_m: 0.2
# MARK、TAG 跟随和旋转重找时的法向退让增益，1/s。越大退得越快，0 只禁止靠近。
approach_recovery_gain: 1.5
# 近距退让预测时长，初值 0.2 s。调大更早刹车，调小更晚介入，0 只看当前距离。
approach_lookahead_s: 0.2
# 实测 Follow 的方位预测时长，初值 0.2 s。调大更早减速，可能拖慢回追，调小更晚介入。
# 0 沿用一帧的实际周期。关闭方位限制请将下方任一方位界设为 0。
bearing_lookahead_s: 0.2
# 实测 Follow 左偏角上限，rad。越小越早限制向左出画。
follow_left_bearing_rad: 0.42
# 实测 Follow 右偏角幅度，rad。越小越早限制向右出画，任一侧为 0 关闭方位限制。
follow_right_bearing_rad: 0.25
# 纵向速度上限，m/s，调小可减轻接近时的过冲
max_vx_mps: 0.4
# 横向速度上限，m/s，给 0.5 m/s 移动框留修正余量
max_vy_mps: 0.8
```

## 联调条件

1. **电控与协议。** 确认电控在非 Auto、投放执行中和已投完时能阻止重复动作，每轮先通知进入 Auto，再重新上报可投状态，旧轮事件不会串入下一轮。确认 `Delivered` 的上报时机已经允许车转动退出。核对正常有图搜索和无图超时归零与协议 §5 的“视觉丢失”口径。涉及协议变更时按[两端约定](../../../protocol/README.md)另行处理。
2. **出口标记。** 规则手册图 3-8 按 TAG36H11 解码得到 ID 1，部署仓当前 `pose.yaml` 仅允许 ID 0、边长 0.15 m。以实物核对 ID、黑框外边长、安装方向及与 MARK 法线同向的前提，再确定白名单和米制尺寸。首版保留部署模板。
3. **对位与视场。** [MARK 模型原点](../../pipeline/src/pose/estimation/pose_estimator.cpp)在左上角，80 mm 图案中心离左边 40 mm。[TAG 原点](../../pipeline/src/pose/tag/tag_detector.cpp)在中心。部署基线的相机平移为 `[0, -0.07, 0]` m，跟随目标为 `[0.27, 0.05]` m。先让车按机构实际投放位置对正，读显示的车体系 y，实测调整 `follow_target_position.y`。单纯把相机光轴对准图案中心只能测图案偏移。外参变化时重新核对两种目标的期望位置。
4. **实车边界。** 部署标定宽 1440 px，fx 约 1143.45，cx 约 666.89，水平半视场约左 30.3°、右 34.1°。板端左 0.25、右 0.32 rad 约束的是位置点，近距离还要检查整幅图案和安装偏差。用轨道最近端、最远端分别验证右移时间、出口可见性和 RFID 触发距离。板端接近 TAG 目标为 `[0.70, 0.09]` m，RFID 中心为 `[1.27, 0.09]` m。实测核对停车点、前后与左右读卡范围。
5. **回放与验收。** 核对重复 Auto、同轮重复事件、带待确认动作退出、迟到 ACK 或 Delivered、连续多轮、断帧与恢复、两种目标的搜索切换和 TAG 对正后位置超差。核对 MARK 扫角、转正、横扫折返、无检出退出及重获连续帧数。另核对 TAG 搜索和 RFID 重试。分别对照距离预测开关下的截断、顿挫和投放落点。MARK 丢检时核对预测帧不计投放、到期当帧转搜索、搜索中等待计时连续、收到 Delivered 优先退出。固定框、匀速往复和随机往复按[实车调参顺序](../../docs/mark-follow-tuning.md#实车调参顺序)验证。
