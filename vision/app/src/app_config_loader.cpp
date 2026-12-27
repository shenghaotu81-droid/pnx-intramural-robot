#include "app_config_loader.hpp"

#include <opencv2/core.hpp>
#include <stdexcept>

namespace app
{
    AppConfig load_app_config(const std::filesystem::path &path)
    {
        cv::FileStorage fs(path.string(), cv::FileStorage::READ);
        if (!fs.isOpened())
            throw std::runtime_error("APP_CONFIG_OPEN_FAILED:" + path.string());

        // 只覆盖 YAML 中给出的字段，其余沿用 AppConfig 的默认值。
        AppConfig config;
        if (!fs["display_enabled"].empty())
            fs["display_enabled"] >> config.display_enabled;
        if (!fs["log_enabled"].empty())
            config.log_enabled = fs["log_enabled"].real() != 0;
        if (!fs["settle_frames"].empty())
            fs["settle_frames"] >> config.settle_frames;
        if (!fs["deliver_settle_frames"].empty())
            fs["deliver_settle_frames"] >> config.deliver_settle_frames;

        if (!fs["enter_drive_speed_mps"].empty())
            fs["enter_drive_speed_mps"] >> config.enter_drive_speed_mps;
        if (!fs["enter_drive_time_s"].empty())
            fs["enter_drive_time_s"] >> config.enter_drive_time_s;
        if (!fs["scan_flip_interval_s"].empty())
            fs["scan_flip_interval_s"] >> config.scan_flip_interval_s;
        if (!fs["mark_search_sweep_rad"].empty())
            fs["mark_search_sweep_rad"] >> config.mark_search_sweep_rad;
        if (!fs["mark_search_distance_m"].empty())
            fs["mark_search_distance_m"] >> config.mark_search_distance_m;
        if (!fs["mark_search_speed_mps"].empty())
            fs["mark_search_speed_mps"] >> config.mark_search_speed_mps;
        if (!fs["rfid_retry_x_m"].empty())
            fs["rfid_retry_x_m"] >> config.rfid_retry_x_m;
        if (!fs["rfid_retry_y_m"].empty())
            fs["rfid_retry_y_m"] >> config.rfid_retry_y_m;
        if (!fs["search_angular_velocity_radps"].empty())
            fs["search_angular_velocity_radps"] >> config.search_angular_velocity_radps;
        if (!fs["search_left_heading_rad"].empty())
            fs["search_left_heading_rad"] >> config.search_left_heading_rad;
        if (!fs["search_right_heading_rad"].empty())
            fs["search_right_heading_rad"] >> config.search_right_heading_rad;
        if (!fs["search_half_zone_timeout_s"].empty())
            fs["search_half_zone_timeout_s"] >> config.search_half_zone_timeout_s;
        if (!fs["camera_failure_timeout_s"].empty())
            fs["camera_failure_timeout_s"] >> config.camera_failure_timeout_s;
        if (!fs["mark_freshness_timeout_s"].empty())
            fs["mark_freshness_timeout_s"] >> config.mark_freshness_timeout_s;
        if (!fs["tag_freshness_timeout_s"].empty())
            fs["tag_freshness_timeout_s"] >> config.tag_freshness_timeout_s;

        if (!fs["deliver_tolerance_x_m"].empty())
            fs["deliver_tolerance_x_m"] >> config.deliver_tolerance_x_m;
        if (!fs["deliver_tolerance_y_m"].empty())
            fs["deliver_tolerance_y_m"] >> config.deliver_tolerance_y_m;
        if (!fs["deliver_heading_tolerance_rad"].empty())
            fs["deliver_heading_tolerance_rad"] >> config.deliver_heading_tolerance_rad;
        if (!fs["deliver_relative_speed_max_mps"].empty())
            fs["deliver_relative_speed_max_mps"] >> config.deliver_relative_speed_max_mps;
        if (!fs["delivered_timeout_s"].empty())
            fs["delivered_timeout_s"] >> config.delivered_timeout_s;

        if (!fs["exit_search_timeout_s"].empty())
            fs["exit_search_timeout_s"] >> config.exit_search_timeout_s;
        if (!fs["exit_tolerance_x_m"].empty())
            fs["exit_tolerance_x_m"] >> config.exit_tolerance_x_m;
        if (!fs["exit_tolerance_y_m"].empty())
            fs["exit_tolerance_y_m"] >> config.exit_tolerance_y_m;

        if (!fs["speed_filter_tau_s"].empty())
            fs["speed_filter_tau_s"] >> config.speed_filter_tau_s;
        if (!fs["min_distance_m"].empty())
            fs["min_distance_m"] >> config.min_distance_m;
        if (!fs["approach_recovery_gain"].empty())
            fs["approach_recovery_gain"] >> config.approach_recovery_gain;
        if (!fs["approach_lookahead_s"].empty())
            fs["approach_lookahead_s"] >> config.approach_lookahead_s;
        if (!fs["bearing_lookahead_s"].empty())
            fs["bearing_lookahead_s"] >> config.bearing_lookahead_s;
        if (!fs["follow_left_bearing_rad"].empty())
            fs["follow_left_bearing_rad"] >> config.follow_left_bearing_rad;
        if (!fs["follow_right_bearing_rad"].empty())
            fs["follow_right_bearing_rad"] >> config.follow_right_bearing_rad;
        if (!fs["max_vx_mps"].empty())
            fs["max_vx_mps"] >> config.max_vx_mps;
        if (!fs["max_vy_mps"].empty())
            fs["max_vy_mps"] >> config.max_vy_mps;
        return config;
    }
} // namespace app
