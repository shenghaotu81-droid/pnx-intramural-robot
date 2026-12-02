# 实地采样与 FOLLOW 回放数据

对应固定相机、MARK 沿轨运动的实地 run `20261202-122337-623`，以及同晚录制的八段手持录像。测量口径、现场条件和当前改动顺序见 [实地分析](../maixcam-pro-field-data-analysis.md)。

| 文件 | 来源与读法 |
| --- | --- |
| [board_profile4.csv](board_profile4.csv) | 2917 帧板端原件，含 `#` 开头的配置和运行信息。按 `frame_id` 查原始四角、采集时戳、源帧号、最近量测和阶段耗时。 |
| [board_y_pairs.csv](board_y_pairs.csv) | 15 对原生双路 Y 图的原始索引。文件路径相对于 `pnx_mark_profile4/20261202-122337-623/`。 |
| [board_follow_replay.csv](board_follow_replay.csv) | 以板端四角和采集时戳复跑 IPPE、G4 和现行 yaw EMA 后，按帧合并的重建结果，含现有 FOLLOW 控制器在自车速度为零时计算的期望指令 `follow_vx_mps/follow_vy_mps/follow_omega_radps`。`ts_us` 为读帧单调时戳，位置和速度的单位为 m 和 m/s，`P` 列为协方差元素，`rot_*` 和 yaw 单位为 rad，`yaw_normal_deg` 为板面法线与光轴夹角（度）。`raw_*` 是名义 PnP 位置，`p_*`、`v_*` 是 G4 输出。 |
| [board_coast_gaps.csv](board_coast_gaps.csv) | 267 段连续 COAST。`s/e/n` 是首末帧号和处理帧数，`prev/next` 为前后量测帧（尾端未恢复为 `-1`）。`first_t/end_t` 是相对首帧 PTS 的时刻，`duration/reacq` 为上次量测到缺口末帧和到重检的 PTS 差，`age` 是程序时钟的量测年龄，时间列用 μs。`refs` 为 `TimeRef` 差，`sigma`、`jump`、`move_pred` 分别是缺口末位置标准差、重检修正和外推距离，单位 m。 |
| [handheld_replay_frames.csv](handheld_replay_frames.csv) | 八段手持录像的 4342 行源帧号和实际时戳，附各离线配置的状态。配置列用 `0` 未建轨、`1` COAST、`2` MEASURED。 |
| [handheld_gaps.csv](handheld_gaps.csv) | 常用对照和新粗匹配候选的逐段缺口。按 `video`、`variant` 查询。`coast=false` 表示首次建轨前，`raw_pts` 和 `next` 是按录像 PTS 算的缺口和到重检的跨度（秒）。`edge=start/end/closed` 分别表示开头、末尾和两端有量测。 |
| [follow_detection_ab.csv](follow_detection_ab.csv) | 作业、C3、15 对原生 Y 图和八段手持录像的单变量粗匹配复跑。记录新增、丢失、共有帧角点变化；手持项另带最长 COAST。 |
| [yaw_realign_follow_replay.csv](yaw_realign_follow_replay.csv) | 同一批原始 yaw 下，现行输出（`ema`）与有界重捕候选（`yaw`）的逐帧对照，单位 rad。`action` 标出开始、正常更新、重捕、门控拒收或缺量测。 |
| [source_files.sha256](source_files.sha256) | 八套视频加时间文件、固定机位逐帧 CSV 和原生 Y 图的 SHA-256，路径相对于 `~/Downloads/experiment-material/`。 |

配置名中的 `bgr` 用现有离线 BGR 输入，`y` 用解码 Y 和 832×624 双线性缩放，`area` 用同尺寸面积插值，`y1248` 用 1248×936 的解码 Y 工作图。`w` 和 `r` 分别为工作图和原图阈值，`e25` 表示 epsilon 2.5；缺省为原图阈值 175、epsilon 4.5。补验中的 `span80/100/120` 按组外接框长边缩放 epsilon，并在 2.5–4.5 px 内限幅。后缀为达到原 epsilon 时的工作图边长（px）。离线复盘的姿态和协方差由记录重建。
