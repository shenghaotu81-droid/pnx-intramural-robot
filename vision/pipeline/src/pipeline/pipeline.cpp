#include "vision/pipeline.hpp"
#include <algorithm>
#include <iostream>

namespace mark
{
    namespace
    {
        tracking::TrackingConfig load_tracker_config(const std::filesystem::path &path)
        {
            auto config = tracking::load_tracking_config(path);
            if (!config.profile_)
                std::cout << "Tracking profile未配置：跳过跟踪数值计算\n";
            return config;
        }
    }

    Pipeline::Pipeline(const std::filesystem::path &config_dir)
        : detector_(detector::load_detector_config(config_dir / "detector.yaml")),
          pose_config_(pose::load_pose_config(config_dir / "pose.yaml")),
          solver_(pose_config_),
          tag_detector_(pose_config_.tag_.allowed_ids_.empty()
                            ? nullptr
                            : std::make_unique<pose::TagDetector>(pose_config_.tag_)),
          tracker_(load_tracker_config(config_dir / "tracking.yaml"))
    {
    }

    PipelineOutput Pipeline::process(const cv::Mat &work_gray, const cv::Mat &original_gray,
                                     const pose::CaptureStamp &stamp)
    {
        if (mark_enabled_)
        {
            last_detection_ = detector_.process({work_gray, original_gray, stamp.frame_id_, stamp.received_us_});
        }
        else
        {
            // 跳过 MARK 检测，发布带本帧帧戳的空结果。
            last_detection_ = {stamp.frame_id_, stamp.received_us_, detector::Status::NOT_DETECTED, {}, {}};
        }

        // 发布的四角用原图坐标，MARK 和 Tag 都按原图尺寸匹配标定。
        const auto size = original_gray.size();

        PipelineOutput output;
        // 即使没有 MARK，也保留一条空观测并继续推进跟踪。
        const auto count = std::max(size_t{1}, last_detection_.detections_.size());
        for (size_t i = 0; i < count; ++i)
            output.poses.push_back(solver_.estimate_mark(last_detection_, i, size, stamp));

        if (tag_detector_ && tag_enabled_)
        {
            last_tags_ = tag_detector_->detect(original_gray, stamp);
            for (size_t i = 0; i < last_tags_.size(); ++i)
            {
                auto &observation = output.poses.emplace_back(pose::estimate_exit(last_tags_[i], size, solver_));
                observation.detection_index_ = i;
            }
        }
        else
        {
            // 跳过 TAG 检测，清空上一帧的角点缓存。
            last_tags_.clear();
        }

        output.tracking = tracker_.step({stamp, output.poses});
        return output;
    }

    void Pipeline::reset() noexcept
    {
        detector_.reset();
        tracker_.reset();
        last_detection_ = {};
        last_tags_.clear();
    }
}
