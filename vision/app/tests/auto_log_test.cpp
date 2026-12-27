// 在临时目录中实读逐轮 CSV，检查控制字段、队列收尾及故障后的下一轮。
#include "../src/auto_log.hpp"

#include <algorithm>
#include <cerrno>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

#ifdef TEST_LOG_SYNC
// 只替换本测试程序的 fsync，模拟存储故障和写盘阻塞。
static std::atomic<int> sync_count{};
static std::atomic<bool> fail_sync{}, hold_sync{};

extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd)
{
    ++sync_count;
    while (hold_sync)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if (fail_sync)
    {
        errno = EIO;
        return -1;
    }
    return __real_fsync(fd);
}
#endif

namespace
{
    namespace fs = std::filesystem;
    using namespace std::chrono_literals;

    void check(bool ok, const char *message)
    {
        if (!ok)
            throw std::runtime_error(message);
    }

    std::vector<std::string> split(const std::string &line)
    {
        std::istringstream input(line);
        std::vector<std::string> fields;
        std::string field;
        while (std::getline(input, field, ','))
            fields.push_back(field);
        return fields;
    }

    void verify(const fs::path &path)
    {
        std::ifstream file(path);
        std::string line, comments;
        while (std::getline(file, line) && line[0] == '#')
            comments += line + '\n';
        check(comments.find("# version 1.0.11\n# start ") == 0 &&
              comments.find("# app.yaml\n# log_enabled: 1") != std::string::npos &&
              comments.find("# serial.yaml\n# missing") != std::string::npos,
              "missing version, start time or original snapshot");
        const auto names = split(line);
        check(names.size() == 103, "incomplete header");
        int frames = 0;
        std::string events;
        while (std::getline(file, line))
        {
            const auto fields = split(line);
            check(fields.size() == names.size(), "wrong CSV width");
            const auto at = [&](const char *key)
            {
                return fields.at(std::find(names.begin(), names.end(), key) - names.begin());
            };
            check(std::stoll(at("time_us")) > 0, "missing monotonic time");
            if (at("row_type") == "event")
            {
                events += at("event") + " ";
                check(at("cmd_vx") == "nan" && at("measured") == "nan", "event leaked frame");
                if (at("event") == "Stage")
                    check(at("from") == "SEARCH_MARK" && at("to") == "FOLLOW_MARK" &&
                          at("reason") == "Confirmed", "missing stage transition");
                continue;
            }
            check(at("row_type") == "frame" && at("frame_id") == std::to_string(++frames),
                  "frame order");
            if (frames == 1)
            {
                check(at("target") == "MARK" && at("measured") == "0" && at("track") == "Coasting" &&
                      at("diagnostics") == "A|B" && at("area_px2") == "12" && at("tz") == "1" &&
                      at("nis") == "4" && at("track_events") == "REJECTED", "raw MARK lost");
                check(at("feedback_vx") == "nan" && at("gyro_omega") == "nan" &&
                      at("omega_source") == "command" && at("heading_ok") == "nan" &&
                      at("window") == "0" && at("d") == "nan", "missing values became zero");
            }
            else if (frames == 2)
            {
                check(at("measured") == "1" && at("window_frames") == "3" &&
                      at("delivery_before") == "WaitWindow" && at("delivery_after") == "WaitAck" &&
                      at("window") == "1" && at("heading_ok") == "1" && at("speed_ok") == "1",
                      "window state reset too early");
                check(at("feedback_vx") == "0" && at("omega_source") == "gyro" &&
                      at("yaw_result") == "Accepted" && at("cmd_vx") == "-0.125" &&
                      at("d_pred") == "0.125" && at("bearing_scale") == "0", "control chain");
            }
            else if (frames == 3)
                check(at("target") == "TAG" && at("pose_reason") == "PNP_NO_LEGAL_SOLUTION" &&
                      at("u0") == "2" && at("tx") == "nan" && at("omega_source") == "feedback" &&
                      at("search_zone") == "Half" && at("window") == "nan", "TAG failure lost");
            else if (frames == 4)
                check(at("detections") == "2" && at("u0") == "nan" && at("tz") == "nan",
                      "ambiguous candidate selected");
            else
                check(at("stage") == "ENTER_DRIVE_MARK" && at("action") == "nan" &&
                      at("measured") == "0" && at("cmd_vx") == "0.25" &&
                      at("cmd_vy") == "0" && at("cmd_omega") == "0",
                      "entry drive was logged as a vision action");
        }
        check(frames == 5 && events == "Mode Stage Deliver Mode ", "missing rows");
    }

    void rounds(const fs::path &root)
    {
        const auto dir = root / "logs";
        {
            app::AutoLog off(false, root, dir.c_str());
            off.begin("Manual");
            off.event("Deliverable");
            off.end("Fault");
        }
        check(!fs::exists(dir), "disabled logger opened a file");

        std::ofstream(root / "app.yaml") << "log_enabled: 1\n";
        {
            app::AutoLog log(true, root, dir.c_str());
            std::ofstream(root / "app.yaml") << "log_enabled: 0\n";
            for (int i = 0; i < 2; ++i)
            {
                log.begin("Manual");
                log.event("Stage", "SEARCH_MARK", "FOLLOW_MARK", "Confirmed");
                mark::PipelineOutput out;
                mark::detector::FrameResult marks;
                marks.detections_.emplace_back().corners_ = {
                    cv::Point2f{0, 0}, {4, 0}, {4, 3}, {0, 3}};
                marks.diagnostics_ = {"A", "B"};
                auto &pose = out.poses.emplace_back();
                pose.source_ = "MARK";
                pose.estimate_.emplace().pose_.t_m_[2] = 1;
                out.tracking.tracks_.emplace_back();
                out.tracking.association_nis_ = 4;
                out.tracking.events_.push_back("REJECTED");

                app::LogFrame f;
                f.stage = "FOLLOW_MARK";
                f.id = 1;
                f.action = app::Action::Follow;
                log.frame(std::move(f), app::Clock::now(), out, marks, {}, nullptr);
                marks.diagnostics_.clear();
                out.tracking.tracks_.front().state_ = mark::tracking::TrackState::Measured;
                log.event("Deliver");
                f = {};
                f.stage = "FOLLOW_MARK";
                f.id = 2;
                f.action = app::Action::Follow;
                f.measured = f.deliverable = f.window = true;
                f.window_frames = 3;
                f.after = app::DeliverState::WaitAck;
                f.info.yaw_result = app::YawResult::Accepted;
                f.conditions.heading_ok = f.conditions.speed_ok = true;
                f.feedback.emplace();
                f.gyro = 0;
                f.sent.velocity.x = -0.125;
                f.projected.approach = app::ApproachInfo{0.125, 0, 0, 0.125};
                log.frame(std::move(f), app::Clock::now(), out, marks, {}, &pose);

                pose.source_ = "APRILTAG";
                pose.estimate_.reset();
                pose.reason_ = "PNP_NO_LEGAL_SOLUTION";
                std::vector<mark::pose::TagObservation> tags(1);
                tags.front().corners_[0].x = 2;
                for (int id : {3, 4})
                {
                    f = {};
                    f.id = id;
                    f.target = adapter::Target::Tag;
                    f.stage = "EXIT_SEARCH_TAG";
                    f.action = app::Action::SearchRotate;
                    f.zone = app::SearchZone::Half;
                    f.feedback.emplace();
                    log.frame(std::move(f), app::Clock::now(), out, marks, tags, nullptr);
                    tags.emplace_back();
                }
                f = {};
                f.id = 5;
                f.stage = "ENTER_DRIVE_MARK";
                f.sent.velocity.x = 0.25;
                log.frame(std::move(f), app::Clock::now(), {}, {}, {}, nullptr);
                log.end("Fault");
                log.event("Ignored");
            }
        }
        int files = 0;
        for (const auto &entry : fs::directory_iterator(dir))
        {
            verify(entry.path());
            ++files;
        }
        check(files == 2, "one Auto overwrote another");
    }

    void failures(const fs::path &root)
    {
        // 目录位置是普通文件。开文件失败后，本轮后续事件全部跳过。
        const auto path = root / "app.yaml";
        app::AutoLog bad(true, root, path.c_str());
        bad.begin("Manual");
        for (int i = 0; i < 100 && bad.recording(); ++i)
            std::this_thread::sleep_for(5ms);
        check(!bad.recording(), "open failure left logger running");
        bad.end("Manual");
#ifdef TEST_LOG_SYNC
        const auto dir = root / "fail";
        app::AutoLog log(true, root, dir.c_str());
        fail_sync = true;
        log.begin("Manual");
        for (int i = 0; i < 400 && log.recording(); ++i)
            std::this_thread::sleep_for(5ms);
        check(!log.recording(), "periodic flush failure ignored");
        log.end("Manual");
        fail_sync = false;

        // 故意阻塞写线程，主线程仍可交付事件。队列满只停本轮。
        const auto before = sync_count.load();
        hold_sync = true;
        log.begin("Manual");
        for (int i = 0; i < 400 && sync_count == before; ++i)
            std::this_thread::sleep_for(5ms);
        const bool blocked = sync_count > before;
        for (int i = 0; i < 150; ++i)
            log.event("Deliverable");
        const bool stopped = !log.recording();
        hold_sync = false;
        check(blocked && stopped, "queue did not stop on stalled storage");
        log.end("Manual");
        std::this_thread::sleep_for(100ms);
        log.begin("Manual");
        check(log.recording(), "previous failure disabled next round");
        log.end("Manual");
#endif
    }
} // namespace

int main()
{
    const auto dir = std::filesystem::temp_directory_path() /
        ("auto-log-" + std::to_string(app::Clock::now().time_since_epoch().count()));
    try
    {
        std::filesystem::create_directory(dir);
        rounds(dir);
        failures(dir);
        std::filesystem::remove_all(dir);
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
