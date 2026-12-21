#include "vision/pipeline.hpp"
#include "assertions.hpp"
#include <iostream>
#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

namespace
{
    using test_support::check;

    // tag36h11 ID 0、1 的八格图案（含黑边），外围留白。消费者只链接 vision_pipeline。
    cv::Mat tag_image(cv::Size size)
    {
        const char *rows[][8]{
            {"00000000", "01101010", "00111010", "00110000",
             "01010000", "00101100", "00001000", "00000000"},
            {"00000000", "01101100", "00101110", "01111000",
             "00110000", "01011010", "00010010", "00000000"}};
        cv::Mat image(size, CV_8UC3, cv::Scalar::all(255));
        for (int tag = 0; tag < 2; ++tag)
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x)
                    if (rows[tag][y][x] == '0')
                        image(cv::Rect(80 + 240 * tag + 20 * x, 80 + 20 * y, 20, 20)).setTo(cv::Scalar::all(0));
        return image;
    }

    mark::PipelineOutput process(mark::Pipeline &pipeline, const cv::Mat &image, uint64_t id)
    {
        cv::Mat gray, work;
        cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
        cv::resize(gray, work, {832, 624});
        const auto original_before = gray.clone();
        const auto work_before = work.clone();
        const auto us = static_cast<int64_t>(id) * 10000;
        auto out = pipeline.process(work, gray, {id, us});
        const auto &raw = pipeline.last_detection();
        check(raw.frame_id_ == id && raw.timestamp_us_ == us, "stale detection");
        check(out.tracking.input_accepted_ && out.tracking.input_stamp_.frame_id_ == id &&
              out.tracking.input_stamp_.received_us_ == us, "tracking lost frame stamp");
        for (const auto &p : out.poses)
            check(p.stamp_.frame_id_ == id && p.stamp_.received_us_ == us, "pose lost frame stamp");
        check(cv::norm(gray, original_before, cv::NORM_INF) == 0 &&
              cv::norm(work, work_before, cv::NORM_INF) == 0, "input image changed");
        return out;
    }

    void sequence(mark::Pipeline &pipeline, const cv::Mat &mark_image)
    {
        auto first = process(pipeline, mark_image, 10);
        check(first.poses.size() == 1 && first.poses[0].estimate_ &&
              first.poses[0].source_ == "MARK", "first MARK missing");
        check(pipeline.last_tag_detection().empty(), "disabled tag detector populated cache");
        check(first.tracking.events_ == std::vector<std::string>{"TRACK_CREATED"} &&
              first.tracking.tracks_.size() == 1, "track creation missing");

        auto next = process(pipeline, mark_image, 11);
        check(next.tracking.association_nis_.has_value() && next.tracking.tracks_.size() == 1 &&
              next.tracking.tracks_[0].velocity_mps_.has_value(), "second measurement lost");

        pipeline.set_mark_detection(false);
        auto disabled = process(pipeline, mark_image, 12);
        const auto &raw = pipeline.last_detection();
        check(raw.status_ == mark::detector::Status::NOT_DETECTED && raw.detections_.empty() &&
              disabled.poses.size() == 1 && disabled.poses[0].source_ == "MARK" &&
              !disabled.poses[0].estimate_, "disabled MARK produced a detection");
        check(disabled.tracking.tracks_.size() == 1 &&
              disabled.tracking.tracks_[0].state_ == mark::tracking::TrackState::Coasting &&
              disabled.tracking.tracks_[0].last_measurement_stamp_.frame_id_ == 11,
              "disabled MARK refreshed the track");

        pipeline.set_mark_detection(true);
        auto resumed = process(pipeline, mark_image, 13);
        check(resumed.poses.size() == 1 && resumed.poses[0].estimate_ &&
              resumed.tracking.tracks_.size() == 1 &&
              resumed.tracking.tracks_[0].last_measurement_stamp_.frame_id_ == 13,
              "re-enabled MARK did not refresh the track");

        cv::Mat blank = cv::Mat::zeros(mark_image.size(), mark_image.type());
        auto coast = process(pipeline, blank, 14);
        check(pipeline.last_detection().detections_.empty() && coast.poses.size() == 1 &&
              coast.poses[0].source_ == "MARK" && !coast.poses[0].estimate_, "empty MARK missing");
        check(coast.tracking.tracks_.size() == 1 &&
              coast.tracking.tracks_[0].state_ == mark::tracking::TrackState::Coasting &&
              coast.tracking.tracks_[0].last_measurement_stamp_.frame_id_ == 13, "coast missing");

        // 复位后空帧不续旧轨迹，新一轮可从帧号和时戳 0 开始。
        pipeline.reset();
        pipeline.reset();
        auto first_blank = process(pipeline, blank, 0);
        check(pipeline.last_detection().status_ == mark::detector::Status::NOT_DETECTED &&
              first_blank.tracking.tracks_.empty(), "frame history or track survived reset");
        auto restarted = process(pipeline, mark_image, 1);
        check(restarted.tracking.events_ == std::vector<std::string>{"TRACK_CREATED"} &&
              restarted.tracking.tracks_.size() == 1 && !restarted.tracking.association_nis_ &&
              !restarted.tracking.tracks_[0].velocity_mps_, "first MARK inherited old state");
        auto confirmed = process(pipeline, mark_image, 2);
        check(confirmed.tracking.tracks_.size() == 1 && confirmed.tracking.tracks_[0].velocity_mps_,
              "second MARK did not initialize velocity after reset");

        // 相机帧号连续时也能换轮。关检测的设置保留，上一帧的检测结果清空。
        pipeline.set_mark_detection(false);
        pipeline.reset();
        check(pipeline.last_detection().detections_.empty(), "MARK cache survived reset");
        auto empty = process(pipeline, mark_image, 3);
        check(!empty.poses.at(0).estimate_ && empty.tracking.tracks_.empty(),
              "reset enabled MARK or retained the track");
    }

    void tag_no_profile(mark::Pipeline &pipeline, const cv::Mat &mark_image)
    {
        auto mark = process(pipeline, mark_image, 20);
        check(mark.poses.size() == 1 && mark.poses[0].estimate_ &&
              mark.tracking.tracks_.empty(), "empty profile should keep MARK pose only");

        const auto tags = tag_image(mark_image.size());
        auto out = process(pipeline, tags, 21);
        check(out.poses.size() == 3 && out.poses[0].source_ == "MARK" &&
              !out.poses[0].estimate_, "expected empty MARK before tag");
        const auto &detections = pipeline.last_tag_detection();
        check(detections.size() == 2, "missing current tag detections");
        for (size_t i = 0; i < detections.size(); ++i)
        {
            const auto &tag = out.poses[i + 1];
            const auto &detection = detections[i];
            check(tag.source_ == "APRILTAG" && tag.detection_index_ == i &&
                  detection.stamp_.frame_id_ == 21, "tag pose did not reference current detection");
            if (detection.id_ == 0)
                check(!tag.estimate_ && tag.reason_ == "METRIC_SIZE_MISSING_OR_INVALID", "nonmetric tag missing");
            else
                check(detection.id_ == 1 && tag.estimate_, "metric tag missing");
        }
        check(out.tracking.tracks_.empty(), "empty profile produced track");

        pipeline.set_tag_detection(false);
        auto disabled = process(pipeline, tags, 22);
        check(disabled.poses.size() == 1 && disabled.poses[0].source_ == "MARK" &&
              pipeline.last_tag_detection().empty(), "disabled TAG produced a detection");
        auto mark_only = process(pipeline, mark_image, 23);
        check(mark_only.poses.size() == 1 && mark_only.poses[0].estimate_, "disabled TAG blocked MARK");

        pipeline.set_tag_detection(true);
        pipeline.set_mark_detection(false);
        auto tag_only = process(pipeline, tags, 24);
        check(tag_only.poses.size() == 3 && tag_only.poses[0].source_ == "MARK" &&
              !tag_only.poses[0].estimate_ && pipeline.last_tag_detection().size() == 2,
              "re-enabled TAG did not detect with MARK disabled");

        process(pipeline, cv::Mat::zeros(mark_image.size(), mark_image.type()), 25);
        check(pipeline.last_tag_detection().empty(), "tag detection survived a miss");

        // TAG 缓存随复位清空，检测器和空跟踪 profile 继续沿用。
        process(pipeline, tags, 26);
        check(pipeline.last_tag_detection().size() == 2, "missing TAG before reset");
        pipeline.reset();
        check(pipeline.last_tag_detection().empty(), "TAG cache survived reset");
        pipeline.set_tag_detection(false);
        pipeline.reset();
        check(process(pipeline, tags, 27).poses.size() == 1, "reset enabled TAG");
        pipeline.set_tag_detection(true);
        check(process(pipeline, tags, 28).poses.size() == 3, "TAG lost after reset");
        pipeline.set_mark_detection(true);
        auto restarted = process(pipeline, mark_image, 29);
        check(restarted.poses.at(0).estimate_ && restarted.tracking.tracks_.empty(),
              "reset changed empty tracking profile");
    }
}

int main(int argc, char **argv)
{
    try
    {
        check(argc == 3 || argc == 4, "expected CONFIG_DIR VIDEO [tag]");
        mark::Pipeline pipeline(argv[1]);
        cv::VideoCapture video(argv[2]);
        cv::Mat image;
        check(video.read(image), "fixture video unreadable");
        check(pipeline.pose_config().camera_.image_size_ == image.size(), "camera config lost");
        if (argc == 4)
            tag_no_profile(pipeline, image);
        else
            sequence(pipeline, image);
        return 0;
    }
    catch (const std::exception &e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
