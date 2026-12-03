# 实地采样与 FOLLOW 回放数据

对应固定相机、MARK 沿轨运动的实地 run `20261202-122337-623`，以及同晚录制的八段手持录像。生产透视归一粗检复跑后的 12 份 CSV 与归档的 `shared_contrast_sha256` 一致。 [实地分析](../maixcam-pro-field-data-analysis.md) · [生产回归](../../implementation/pipeline-mark-robustness.md)

| 文件 | 来源与读法 |
| --- | --- |
| [board_profile4.csv](board_profile4.csv) | 2917 帧板端原件，含 `#` 开头的配置和运行信息。按 `frame_id` 查原始四角、采集时戳、源帧号、最近量测和阶段耗时。 |
| [board_y_pairs.csv](board_y_pairs.csv) | 15 对原生双路 Y 图的原始索引。文件路径相对于 `pnx_mark_profile4/20261202-122337-623/`。 |
| [board_follow_replay.csv](board_follow_replay.csv) | 以板端四角和采集时戳复跑 IPPE、G4 和改前 yaw EMA 后，按帧合并的重建结果，含当时 FOLLOW 控制器在自车速度为零时计算的期望指令 `follow_vx_mps/follow_vy_mps/follow_omega_radps`。`ts_us` 为读帧单调时戳，位置和速度的单位为 m 和 m/s，`P` 列为协方差元素，`rot_*` 和 yaw 单位为 rad，`yaw_normal_deg` 为板面法线与光轴夹角（度）。`raw_*` 是名义 PnP 位置，`p_*`、`v_*` 是 G4 输出。 |
| [board_coast_gaps.csv](board_coast_gaps.csv) | 267 段连续 COAST。`s/e/n` 是首末帧号和处理帧数，`prev/next` 为前后量测帧（尾端未恢复为 `-1`）。`first_t/end_t` 是相对首帧 PTS 的时刻，`duration/reacq` 为上次量测到缺口末帧和到重检的 PTS 差，`age` 是程序时钟的量测年龄，时间列用 μs。`refs` 为 `TimeRef` 差，`sigma`、`jump`、`move_pred` 分别是缺口末位置标准差、重检修正和外推距离，单位 m。 |
| [handheld_replay_frames.csv](handheld_replay_frames.csv) | 八段手持录像的 4342 行源帧号和实际时戳，附各离线配置的状态。配置列用 `0` 未建轨、`1` COAST、`2` MEASURED。 |
| [handheld_gaps.csv](handheld_gaps.csv) | 常用对照和 `warp_layout` 的逐段缺口。`warp_shared_contrast` 手持回放逐字节一致，可直接使用该缺口记录。按 `video`、`variant` 查询。`coast=false` 表示首次建轨前，`raw_pts` 和 `next` 是按录像 PTS 算的缺口和到重检的跨度（秒）。`edge=start/end/closed` 分别表示开头、末尾和两端有量测。 |
| [follow_detection_ab.csv](follow_detection_ab.csv) | 作业、C3、15 对原生 Y 图和八段手持录像的粗匹配复跑。记录新增、丢失、共有帧角点变化，手持项另带最长 COAST。 |
| [coarse_geometry_trace.csv](coarse_geometry_trace.csv) | 123000 第 120、180 帧和 123317 第 540 帧的 MARK 邻接组。记录决定结果的角片探针、凹点、首次成四点的凸包和四角归属。 |
| [coarse_epsilon_scan.csv](coarse_epsilon_scan.csv) | 三帧在 1–6 px、步进 0.001 px 的基准扫描中连续通过的区间，含两端。`all` 同时按扫描值改三个阶段，`topology_verify` 保持组凸包基准为 4.5 px。区间留空表示该扫法全程未通过。 |
| [coarse_stage_ablation.csv](coarse_stage_ablation.csv) | 对角片筛选、组凸包、四角归属复核分别用 4.5 或 2.5 px，记录整帧粗候选数 `coarse_count` 和最终检测数 `detect_count`。 |
| [coarse_robustness_windows.csv](coarse_robustness_windows.csv) | §5.1 的三个窗口加三个窗口外的回归帧，共 317 行。`vpss_pts` 单位为 μs，`vpss_time_ref` 是源帧计数。状态 `0/1/2` 分别为未建轨、COAST、MEASURED。`checked_visible_and_correct=1` 表示人工核过 MARK 完整可见且新框落点正确，空白表示本次未标注。`qw0`–`qw7` 是原图的四角 `x,y`，`warp_layout` 和 `warp_shared_contrast` 的状态及四角一致。可与 `handheld_replay_frames.csv` 按录像编号和帧下标连接。 |
| [远距逐帧图](coarse_warp_far_contact.jpg) · [偏角逐帧图](coarse_warp_angle_contact.jpg) | 远距 139–201、偏角 525–554 的原图 Y 裁区，保留各裁区的比例。绿色线为透视归一候选通过原图精修后的最终四角，数字是源录像帧下标。 |
| [coarse_warp_host_cost.csv](coarse_warp_host_cost.csv) · [coarse_warp_contrast_cost.csv](coarse_warp_contrast_cost.csv) · [coarse_warp_production_cost.csv](coarse_warp_production_cost.csv) | 分别比较逐片拓扑与五门槛 warp、两版 warp、改前拓扑与生产 warp。各轮均在 15 对实地及 8 对文字 Y 图上预分割后交替执行粗匹配和 ROI 精修。表内 P50/P95 为每帧各 31 次的 μs，`*_coarse` 是提交给 ROI 的候选数，`*_final` 是发布的 MARK 数。文字源帧来自 `files/chat`。 [第四轮图像索引](../../board/round-4/pnx_mark_profile4_images.csv) |
| [coarse_warp_contrast_replay.csv](coarse_warp_contrast_replay.csv) | 五门槛、仅比较采样点亮暗顺序、采样点相对对比和统一的区域判据四路回放。表内含各自发布次数，以及五门槛和统一区域判据完整回放文件的 SHA-256。 |
| [coarse_warp_contrast_scores.csv](coarse_warp_contrast_scores.csv) | 96 个窗口 MARK、23 个合成方片和 209 个文字方片的逐候选分数。`proposal` 从零开始，按该帧中提交给灰度验证的次序排列。 |
| [coarse_warp_contrast_photometry.csv](coarse_warp_contrast_photometry.csv) | 原上板素材的 5675 个已有发布方片及合成与文字对照，在亮度扰动后的通过计数和极值。`priority_windows` 是其中明确核过框的 96 个，和 `previous_published` 有重叠。模拟仅改变已归一的方片。 |
| [yaw_realign_follow_replay.csv](yaw_realign_follow_replay.csv) | 同一批原始 yaw 下，改前输出（`ema`）与有界重捕原型（`yaw`）的逐帧对照，单位 rad。`action` 标出开始、正常更新、重捕、门控拒收或缺量测。原型用三帧窗口及 0.05 rad 一致性阈值。 [重捕状态与口径](../../../../controller/docs/yaw-reacquisition-plan.md) |
| [yaw_reacquisition_production_replay.csv](yaw_reacquisition_production_replay.csv) | 用同一批 2917 帧和实地外参调用生产 Adapter 与 Controller。`ts_us` 为读帧时戳，`last_accepted_yaw_us` 为 getter 的最后采用时刻，等于本帧时戳表示在本帧采用，有缺测或拒收时沿用旧值。`vx_mps/vy_mps/omega_radps` 是 FOLLOW 指令，`smoothed_yaw_rad` 以期望航向 0、航向增益 3 从角速度指令反算。 [生产回放口径](../../implementation/controller-yaw-reacquisition.md) |
| [follow_translation_limited_gaps.csv](follow_translation_limited_gaps.csv) | 同一批 2917 帧经测试入口复跑后，归档 22 段超过 500 ms 的窗口。`first_zero_frame` 到 `last_zero_frame` 为两轴发零指令的连续区间，包含首尾帧。`first_age_us/end_age_us` 是区间首尾的 G4 位置量测年龄，`peak_prior_speed_mps` 是同区间改前平移速度模长峰值。`resume_*` 记录首个恢复量测的帧和发送的两轴平移，采样结束仍在缺口时留空。 [平移回放口径](../../implementation/follow-translation-freshness.md) |
| [source_files.sha256](source_files.sha256) | 八套视频加时间文件、固定机位逐帧 CSV 和原生 Y 图的 SHA-256，路径相对于 `~/Downloads/experiment-material/`。 |

配置名中的 `bgr` 用现有离线 BGR 输入，`y` 用解码 Y 和 832×624 双线性缩放，`area` 用同尺寸面积插值，`y1248` 用 1248×936 的解码 Y 工作图。`w` 和 `r` 分别为工作图和原图阈值，`e25` 表示 epsilon 2.5，缺省为原图阈值 175、epsilon 4.5。`span80/100/120` 是按组外接框长边缩放的早期原型，后缀为达到原基准时的工作图边长（px）。离线复盘的姿态和协方差由记录重建。

`short_topology` 是采用组短边除以 100 缩放角片识别和复核基准的对照。`short` 同时缩放组凸包，`geomean` 在三处使用组长短边的几何平均值除以 100，`aspect_topology` 只在角片和复核用短边除以 `max(长边, 100)`。这几项对照的基准限幅在 2.5–4.5 px。`short_floor225/275` 分别将下限改为 2.25/2.75 px。`low_pass` 在三处各增加实际为 1.25 px 的最后一次探针。`replace_half`、`replace_high`、`replace_high_dyadic` 分别只在角片和复核中替换现有 `0.5×`、`2×`、`2×` 探针，新探针在 4.5 px 基准下分别为 1.25、1.25、1.125 px。

`warp_shared_contrast` 是 §5.1 选定的方案。`warp_layout` 是使用五个门槛的前版。`layout0` 是整组凸包与原图透视归一的初版，`layout_work` 在组内去小白碎片并在工作灰度图验布局，早于双臂和短 M 凹口验证。`layout_bits2` 是原图归一后对灰度采样做二值布局比对的对照，允许两项普通采样偏离，短角的两个臂位均须落在白阈以下。`tight_adj` 在五门槛版中把邻接跨度缩为原来的 22/30。`default_baseline`、`default_warp`、`default_warp_shared_contrast` 使用源码通用的 200 / 200 / 2.0 配置，后两者的增减均相对于 `default_baseline`。其它结构对照以板端 232 / 175 / 4.5 为基准。

区域亮暗判据在数据表中以等价的有符号分数表示。设 `Δ=μW−μB`，每对白区、暗区的分数是 `ρ=Δ/√(Δ²+2(σW²+σB²))`，分母为零时记 0。单个排列取最弱的一对，四种短角排列再取最大值，通过条件等价于分数大于 `1/√3`。这是同一条判据的读数形式，程序只比较均值差和合并标准差。

顶点记录用工作图坐标，`points` 按 `x y|x y|…` 存储。`group` 和 `contour_rect` 行的两个坐标是外接框左上和右下开区间端点，`choices` 是组内成员数或原轮廓点数，`concave/flat` 此时是宽和高。角片简化行的 `value` 是单次实际 epsilon，`topology6/verify6` 行给出六点形状与凹角下标，`accept` 表示首次通过，`also_accept` 是诊断额外打印出的后续探针结果。`owner` 行的 `choices` 是候选四角下标。`physical_span` 行的 `value` 是角片相对边长，`choices` 是到该点累计识别的短角片数。`group_result` 收录该组最后保留或拒绝的四角。
