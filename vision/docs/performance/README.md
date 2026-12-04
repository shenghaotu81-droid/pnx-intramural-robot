# 视觉性能报告与数据

实地数据支持的三项代码工作已完成，依次是 MARK 粗检鲁棒性、yaw 有界重捕和 FOLLOW 测试入口的平移保护。三步均已完成主机验证与 MaixCAM 交叉编译。下一轮先上板测帧率，可在室内进行。比赛机位覆盖、有参考角的航向表现和车体联调另有验收口径。以下按时间列出各轮报告和数据。 [下一轮板测步骤](implementation/follow-translation-freshness.md#下一轮板测)

| 阶段 | 报告与结论 | 数据 |
| --- | --- | --- |
| 电脑端初查 | [电脑端初步判断](desktop/maixcam-pro-desktop-preliminary.md)。从旧 BGR 链路盘点拷贝、缩图和全图精修，提出板端分段计时。 | 报告内列出离线录像、样本与配置。 |
| 板测第一轮 | [首轮实机性能分析](board/round-1/maixcam-pro-board-profile.md)。软件缩小工作图和预览分别约 110 和 73 ms，全图精修中位数约 129 ms。 | [profile1 逐帧原件](board/round-1/pnx_mark_profile.csv) |
| 双灰度、VPSS 和 VO | [双灰度与 ROI 精修](implementation/pipeline-grayscale-roi.md) 保住作业 1088、C3 835 和逐帧输出。[VPSS 与 VO](implementation/maixcam-pro-vpss-vo.md) 记录板端直出双灰度及硬件显示缩放。 | 离线回放结果和板上验收项见两份报告。 |
| 板测第二轮 | [第二轮 v0.1.2](board/round-2/maixcam-pro-board-profile-round2.md) 显示取帧等待和 OSD 仍占预算。[双缓冲对照](board/round-2/maixcam-pro-board-profile-buff2.md) 定位双缓冲的收益及密集轮廓下粗匹配长尾。 | [profile2 单缓冲](board/round-2/pnx_mark_profile2.csv) · [profile2 双缓冲](board/round-2/pnx_mark_profile2_buff2.csv) |
| 板测第三轮 | [第三轮分段报告](board/round-3/maixcam-pro-board-profile-round3.md)。文字慢帧的邻接分组占主要耗时，另量了阈值缓冲复用与 OSD 的收益。 | [逐帧原件](board/round-3/pnx_mark_profile3.csv) · [轮廓复跑对照](board/round-3/pnx_mark_profile3_contour_replay.csv) · [双路 Y 图索引](board/round-3/pnx_mark_profile3_images.csv) |
| 粗匹配与阈值复用 | [三项等价优化与缓冲复用](implementation/pipeline-coarse-match-buffer-reuse.md)。轴向排除、少顶点剪枝、下标链和阈值复用均守住离线输出。 | 报告引用第三轮 CSV，含同帧主机 A/B 和离线回归。 |
| v0.1.3 照片与板测第四轮 | [屏摄照片](board/round-4/maixcam-pro-board-v0.1.3-photos.md) 标注照片帧率估算前提和移动屏摄漏检证据。[第四轮分段报告](board/round-4/maixcam-pro-board-profile-round4.md) 实测固定 MARK 18.80 Hz，并定位密集文字的秒级邻接长尾。 | [逐帧原件](board/round-4/pnx_mark_profile4.csv) · [分段汇总](board/round-4/pnx_mark_profile4_summary.csv) · [双路 Y 图索引](board/round-4/pnx_mark_profile4_images.csv) · [移动缩略图索引](board/round-4/pnx_mark_profile4_motion_preview.csv) · [可见性标记](board/round-4/pnx_mark_profile4_visibility.csv) |
| 实地与 FOLLOW 补验 | [实地分析](field/maixcam-pro-field-data-analysis.md)。固定相机拍沿轨运动的 MARK，发现实地粗匹配没有复现屏摄文字长尾，FOLLOW 的长缺口和航向门控更值得先处理。补做小轮廓组简化和 yaw 重捕对照。 | [实地数据索引](field/data/README.md)，含原始逐帧采样、检测 A/B、位置与航向回放、缺口和输入校验。 |
| 粗检鲁棒性复盘 | [实地分析 §5.1](field/maixcam-pro-field-data-analysis.md#先改粗匹配的小尺度轮廓)。逐片 epsilon 调整存在长缺口。透视归一验真追回指定远距 63/63、偏角 30/30，保住四个回归帧及作业、C3 的逐字节输出。 | [角片顶点](field/data/coarse_geometry_trace.csv) · [epsilon 扫描](field/data/coarse_epsilon_scan.csv) · [分段对照](field/data/coarse_stage_ablation.csv) · [窗口逐帧与图像](field/data/README.md) |
| 透视归一的亮暗判据 | [统一的区域亮暗判据](field/maixcam-pro-field-data-analysis.md#第一步先找四边形再按归一后的-mark-布局验真)。一条规则替代五个门槛，保住已归档的正样本回放，密集文字样本未误检。 | [回放校验值](field/data/coarse_warp_contrast_replay.csv) · [亮度扰动](field/data/coarse_warp_contrast_photometry.csv) · [两版主机耗时](field/data/coarse_warp_contrast_cost.csv) |
| 透视归一粗检落地 | [检测实施报告](implementation/pipeline-mark-robustness.md)。生产管线复用归一方片，12 份回放与已确认原型逐字节一致。 | [回放校验值](field/data/coarse_warp_contrast_replay.csv) · [指定窗口与四角](field/data/coarse_robustness_windows.csv) · [生产主机耗时](field/data/coarse_warp_production_cost.csv) |
| yaw 有界重捕设计 | [第二步方案](../../controller/docs/yaw-reacquisition-plan.md)。连续一致的越门限 yaw 可按单步上限重捕，缺测或量测走散清窗。已有 40 帧门控锁死在复盘中消失。 | [2917 帧航向回放](field/data/yaw_realign_follow_replay.csv) |
| yaw 有界重捕落地 | [航向实施报告](implementation/controller-yaw-reacquisition.md)。生产控制器的最长连续拒收从 2.018 s 降至 0.245 s，线速度指令逐帧一致，航向采用时刻可通过 getter 读取。 | [2917 帧生产回放与采用时戳](field/data/yaw_reacquisition_production_replay.csv) |
| FOLLOW 平移输出保护 | [平移实施报告](implementation/follow-translation-freshness.md)。测试入口在 G4 位置量测年龄超过 0.50 s 后发零平移。回放 22 段共 340 帧触发，持续量测和短缺口沿用原指令。 | [触发区间与重检指令](field/data/follow_translation_limited_gaps.csv) |
| 板外亮片干扰复盘 | [边线支撑验证](desktop/mark-quad-bright-clutter.md)。按 MARK 白臂的透视投影下界选择候选，仓外原型追回屏摄 41/41 帧及实地 123046 的 72/72 帧。此方案保留为历史对照。 | [屏摄与实地边界逐帧对照](desktop/data/mark-clutter-replay.csv) · [123046 检出图](desktop/data/mark-clutter-123046-contact.jpg) |
| 轴向成框与快移屏摄 | [简化方案和快移分析](desktop/mark-projection-motion.md)。凸包前按独立轮廓的轴向投影排除孤立亮片，保住实地与基准录像上的原有检出。三个快移窗从 15 个到 54 个发布框，其中 3 个明显错框、2 个因重影难判。 | [快移逐帧对照](desktop/data/mark-projection-motion.csv) · [典型二值图](desktop/data/mark-projection-motion-examples.jpg) · [实际四角叠图](desktop/data/mark-projection-motion-quads.jpg) |
| 黑板边界验证 | [黑板边界验证](desktop/mark-blackboard-strategy.md)。核对了识别板与白图案的规则尺寸。自动暗底分组在屏摄追回 41/41，实地 123046 仍是 0/72。轴向排除通过这批实地回归，保留为孤立亮片的对照。 | [暗阈扫描及裁切回放](desktop/data/mark-blackboard-replay.csv) · [屏摄与实地暗区叠图](desktop/data/mark-blackboard-contours.jpg) |
| 多类板外亮片与 MARK 布局 | [按布局选角](desktop/mark-clutter-layout.md)。先按三 L 一短 M 的结构选参与成框的白片，多类合成干扰在原型上 **120/120** 保持原四角，轴向对照 **54/120**。保留实地旧回归，并定位大亮带挤掉真角片的尺寸筛选问题。 | [合成四角](desktop/data/mark-layout-clutter-synthetic.csv) · [大亮带对照](desktop/data/mark-layout-clutter-large.csv) · [旧素材回放](desktop/data/mark-layout-clutter-replay.csv) · [主机耗时](desktop/data/mark-layout-clutter-host-cost.csv) |
| 板外亮片、错框与成像的实施顺序 | [检测修正实施方案](desktop/mark-detection-implementation-plan.md)。第一步恢复四片组合逐套验真，择一送原图精修。第二步用实测外边约束短 M 的归属与拟合范围。 | [两步原型联跑](desktop/data/mark-final-refinement-replay.csv) · [确认的屏摄验收](desktop/data/mark-final-screen-acceptance.csv) · [短角修正图](desktop/data/mark-final-short-corner-comparison.jpg) |
| 单次成框收敛试验 | [单次成框和验真复核](desktop/mark-detection-implementation-plan.md#单次成框和验真复核)。三长 L 选片追回已确认的 19 帧，仍漏掉 1331、1732 等应检画面。放宽短 M 暗间隙会放出错框。 | [联跑逐帧差异汇总](desktop/data/mark-single-validation-follow-up.csv) · [漏检和错框叠图](desktop/data/mark-single-validation-follow-up.jpg) · [同机计时](desktop/data/mark-single-validation-host-cost.csv) |
| 板外亮片排除落地 | [第一步实施报告](implementation/pipeline-mark-clutter.md)。四片候选验真择一，板端配置回放与定稿原型一致，123046 开头两种缩图均追回 72/72。短 M 的错框归属留在第二步。 | [主机回放与校验值](implementation/data/mark-clutter-replay.csv) · [屏摄验收角点](implementation/data/mark-clutter-screen-acceptance.csv) · [同机计时](implementation/data/mark-clutter-host-cost.csv) |

原始大视频、PGM 和运行日志仍按各轮报告中的回传路径查找。图片索引内的相对路径以原回传目录为起点。
