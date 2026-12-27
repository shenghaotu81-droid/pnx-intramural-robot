// 正式主程序参数：显示、连续确认、搜索、投放、退出和速度限制。
#pragma once

namespace app
{
    // 以下默认值供首次联调，待实车调。
    struct AppConfig
    {
        bool display_enabled = true; // 调试时推屏，比赛时关闭
        bool log_enabled = false;    // 每轮 Auto 写一份 CSV，比赛时关闭

        int settle_frames = 3;         // 找到目标、卡边、到位和对正的连续确认帧数
        int deliver_settle_frames = 5; // 投放窗口连续确认帧数

        double enter_drive_speed_mps = 0.0; // 进场前进速度，m/s，0 跳过
        double enter_drive_time_s = 0.0;    // 进场直行时长，s，0 跳过

        double scan_flip_interval_s = 2.5;     // 开局先转 T 秒，之后每 2T 秒换向
        double mark_search_sweep_rad = 1.0;     // MARK 单侧扫角，rad，0 跳过扫角
        double mark_search_distance_m = 1.42;   // MARK 横扫单程覆盖距离，m
        double mark_search_speed_mps = 0.3;     // MARK 横扫速率，m/s
        double rfid_retry_x_m = 0.15;           // RFID 前后重试单侧幅度，m
        double rfid_retry_y_m = 0.15;           // RFID 左右重试单侧幅度，m
        double search_angular_velocity_radps = 0.2; // 重找速率，rad/s，取绝对值，0 停转
        double search_left_heading_rad = -0.5;      // 重找左界，rad
        double search_right_heading_rad = 0.5;      // 重找右界，rad
        double search_half_zone_timeout_s = 8.0;    // 半区摆扫时限，s，0 直接扫全区

        double camera_failure_timeout_s = 0.5; // 有效控制命令最长保留时间，s
        double mark_freshness_timeout_s = 2.0; // MARK 丢检后预测跟随的时限，s
        double tag_freshness_timeout_s = 0.5;  // TAG 丢检后转搜索的时限，s

        double deliver_tolerance_x_m = 0.04;         // 投放纵向位置容差，m
        double deliver_tolerance_y_m = 0.03;         // 投放横向位置容差，m
        double deliver_heading_tolerance_rad = 0.15; // 投放航向容差，rad
        double deliver_relative_speed_max_mps = 0.1; // 投放时表观速度模长须小于此值，m/s
        double delivered_timeout_s = 3.0;            // 收到 ACK 后等待 Delivered 的时限，s

        double exit_search_timeout_s = 6.0; // 退出平移找 TAG 的时限，s
        double exit_tolerance_x_m = 0.04;   // TAG 纵向位置容差，m
        double exit_tolerance_y_m = 0.03;   // TAG 横向位置容差，m

        double speed_filter_tau_s = 0.1;        // Follow 速度低通时间常数，s，0 直通
        double min_distance_m = 0.2;           // 近距法向投影阈值，m，0 关闭
        double approach_recovery_gain = 1.5;   // 过近时的法向退让增益，1/s，0 只禁止靠近
        double approach_lookahead_s = 0.2;     // 近距预测时长，s，0 只看当前距离
        double bearing_lookahead_s = 0.2;      // Follow 方位预测时长，s，0 用一帧
        double follow_left_bearing_rad = 0.42; // Follow 左允许偏角，rad
        double follow_right_bearing_rad = 0.25; // Follow 右允许偏角幅度，rad，任一侧为 0 关闭
        double max_vx_mps = 0.4;               // 纵向速度绝对值上限，m/s
        double max_vy_mps = 0.8;               // 横向速度绝对值上限，m/s
    };
} // namespace app
