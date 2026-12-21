#pragma once

#include "vision/detection/detector.hpp"
#include "vision/pose/pose_estimator.hpp"
#include "vision/pose/tag_detector.hpp"
#include "vision/tracking/target_tracker.hpp"
#include "vision/types/pose_types.hpp"
#include "vision/types/tracking_types.hpp"
#include <filesystem>
#include <memory>
#include <opencv2/core.hpp>
#include <vector>

namespace mark
{

    // 输出：pipeline 每帧还给 app 的东西。
    struct PipelineOutput
    {
        // G4：tracks_ + events_ + NIS。
        tracking::TrackingResult tracking;
        // G2：位姿观测，source_ 区分 MARK / APRILTAG。
        std::vector<pose::PoseObservation> poses;
    };

    // 按帧调用的管线：拥有 detector + pose estimator + tag detector + tracker，
    // 串联检测、位姿、跟踪三步，替代 offline_runner 里内联的逐帧链。
    // 有状态（tracker 跨帧演进），不可拷贝。
    class Pipeline
    {
      public:
        // 构造时加载 detector.yaml / pose.yaml / tracking.yaml（从配置目录）。
        explicit Pipeline(const std::filesystem::path &config_dir);
        Pipeline(const Pipeline &) = delete;
        Pipeline &operator=(const Pipeline &) = delete;

        // 同一帧流复用一个实例，按序串行调用。
        // 调用方提供同帧、同视野的 CV_8UC1 灰度图，尺寸由调用方决定。
        // 工作图供 MARK 粗检，原图供 MARK 精修与 AprilTag。帧戳包含帧号与接收时间（微秒）。
        PipelineOutput process(const cv::Mat &work_gray, const cv::Mat &original_gray,
                               const pose::CaptureStamp &stamp);

        // 新一轮首帧前调用。清空帧序、跟踪状态和两路检测结果，保留配置和检测开关。
        void reset() noexcept;

        // 两个开关默认开启，从下一次 process 生效；TAG 还需要配置白名单。
        // 关闭 MARK 时发布带本帧帧戳的空 MARK 观测，关闭 TAG 时不发布 APRILTAG 观测。
        // 跟踪器仍按配置的来源逐帧推进。
        void set_mark_detection(bool enabled) { mark_enabled_ = enabled; }
        void set_tag_detection(bool enabled) { tag_enabled_ = enabled; }

        // 配置借自本实例，其中的 Mat 及其共享数据只供读取。
        const pose::PoseConfig &pose_config() const { return pose_config_; }

        // 两个检测接口都借用本帧缓存。process 正常返回后读取，跨帧或跨 reset 保留请复制。
        const detector::FrameResult &last_detection() const { return last_detection_; }
        // APRILTAG 位姿观测的 detection_index_ 对应此处的原图角点检测。未启用时为空。
        const std::vector<pose::TagObservation> &last_tag_detection() const { return last_tags_; }

      private:
        detector::Detector detector_;
        pose::PoseConfig pose_config_;
        pose::PoseEstimator solver_;
        std::unique_ptr<pose::TagDetector> tag_detector_;
        tracking::TargetTracker tracker_;
        detector::FrameResult last_detection_;
        std::vector<pose::TagObservation> last_tags_;
        bool mark_enabled_ = true;
        bool tag_enabled_ = true;
    };

} // namespace mark
