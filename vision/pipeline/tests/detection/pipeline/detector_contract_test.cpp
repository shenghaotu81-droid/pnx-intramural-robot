#include "vision/detection/detector.hpp"
#include "vision/config/detector_config.hpp"
#include "block3_fixture.hpp"
#include "assertions.hpp"
#include <iostream>
int main()
{
    try{
        using test_support::check;
        mark::detector::Detector detector(mark::detector::load_detector_config(std::filesystem::path(VISION_SOURCE_ROOT) / "config/detector.yaml"));
        auto scene = fixture::scene();
        const auto &work = scene.frame.image_;
        const auto &original = scene.frame.original_image_;
        const auto work_before = work.clone();
        const auto original_before = original.clone();
        auto first = detector.process({work, original, 0, 0});
        check(first.status_ == mark::detector::Status::DETECTED && first.detections_.size() == 1, "valid scene lost");
        check(cv::norm(work, work_before) == 0 && cv::norm(original, original_before) == 0, "detector edited source");
        check(detector.process({work, original, 0, 1}).status_ == mark::detector::Status::INVALID_INPUT, "duplicate accepted");
        check(detector.process({work, original, 1, 2}).status_ == mark::detector::Status::DETECTED, "failed recovery");
        detector.reset();
        check(detector.process({{}, original, 0, 0}).status_ == mark::detector::Status::INVALID_INPUT, "empty input");
        const cv::Mat bgr(20, 20, CV_8UC3);
        check(detector.process({bgr, original, 0, 0}).status_ == mark::detector::Status::INVALID_INPUT, "BGR work input");
        check(detector.process({work, bgr, 0, 0}).status_ == mark::detector::Status::INVALID_INPUT, "BGR original input");
        check(detector.process({cv::Mat::zeros(work.size(), work.type()), original, 0, 0}).status_ == mark::detector::Status::NOT_DETECTED, "black work image became MARK");
        return 0;
    }
    catch (const std::exception &e){
        std::cerr << e.what() << '\n';
        return 1;
    }
}
