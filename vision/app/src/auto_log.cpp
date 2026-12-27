// 每轮 Auto 一个 CSV。文件名取本地时间，帧和事件使用同一个单调时钟。
#include "auto_log.hpp"

#include "controller/yaw_filter.hpp"

#include <cerrno>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <system_error>
#include <utility>
#include <unistd.h>

namespace app
{
    namespace
    {
        // 运行配置只在启动时加载，换轮不重读磁盘上的新值。
        std::string snapshot(const std::filesystem::path &dir)
        {
            std::ostringstream text;
            for (const char *name : {"adapter", "actions", "app", "controller", "detector", "gyro",
                                     "pose", "camera", "calibration", "tracking", "tracking_profile",
                                     "serial"})
            {
                const std::string filename = std::string(name) + ".yaml";
                text << "# " << filename << '\n';
                std::ifstream input(dir / filename);
                std::string line;
                while (std::getline(input, line))
                    text << "# " << line << '\n';
                if (!input.eof())
                    text << "# missing\n";
            }
            return text.str();
        }

        // 控制选中的位姿优先。未采纳时只取唯一检测，保留解算失败或跟踪拒收的现场。
        void capture(LogFrame &f, const mark::PipelineOutput &out,
                     const mark::detector::FrameResult &marks,
                     const std::vector<mark::pose::TagObservation> &tags,
                     const mark::pose::PoseObservation *pose)
        {
            const bool is_mark = f.target == adapter::Target::Mark;
            f.detections = is_mark ? marks.detections_.size() : tags.size();
            if (is_mark)
            {
                f.diagnostics = marks.diagnostics_;
                f.track_events = out.tracking.events_;
                f.nis = out.tracking.association_nis_;
                if (!out.tracking.tracks_.empty())
                    f.track = out.tracking.tracks_.front().state_;
            }
            if (!pose && f.detections != 1)
                return;

            const auto index = pose ? pose->detection_index_ : 0;
            auto &corners = f.corners.emplace();
            for (std::size_t i = 0; i < corners.size(); ++i)
                corners[i] = is_mark ? cv::Point2d(marks.detections_[index].corners_[i])
                                  : tags[index].corners_[i];
            if (!pose)
                for (const auto &p : out.poses)
                    if (p.source_ == (is_mark ? "MARK" : "APRILTAG") && p.detection_index_ == index)
                    {
                        pose = &p;
                        break;
                    }
            if (pose)
            {
                f.estimate = pose->estimate_;
                f.pose_reason = pose->reason_;
            }
        }

        // 单帧多条诊断用 | 分隔，保留一条记录一行。
        std::string reasons(const std::vector<std::string> &items)
        {
            std::string text;
            for (const auto &item : items)
            {
                if (!text.empty())
                    text += '|';
                text += item;
            }
            for (char &c : text)
                if (c == ',' || c == '\n' || c == '\r' || c == '"')
                    c = ' ';
            return text.empty() ? "nan" : text;
        }
    } // namespace

    AutoLog::AutoLog(bool enabled, const std::filesystem::path &config_dir,
                     const char *directory) noexcept
    {
        if (!enabled)
            return;
        try
        {
            directory_ = directory;
            snapshot_ = snapshot(config_dir);
            rows_.resize(128);
            worker_ = std::thread(&AutoLog::run, this);
        }
        catch (const std::exception &error)
        {
            std::fprintf(stderr, "AUTO_LOG_INIT: %s\n", error.what());
        }
    }

    AutoLog::~AutoLog()
    {
        if (!worker_.joinable())
            return;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
        }
        ready_.notify_one();
        worker_.join();
    }

    void AutoLog::begin(const char *from) noexcept
    {
        if (!worker_.joinable())
            return;
        ++round_;
        active_ = true;
        enqueue({Kind::Begin, round_, Clock::now(), std::time(nullptr), "Mode", from, "Auto"});
    }

    void AutoLog::end(const char *to) noexcept
    {
        if (recording())
            enqueue({Kind::End, round_, Clock::now(), 0, "Mode", "Auto", to});
        active_ = false;
    }

    void AutoLog::event(const char *name, const char *from, const char *to,
                        const char *reason) noexcept
    {
        if (recording())
            enqueue({Kind::Event, round_, Clock::now(), 0, name, from, to, reason});
    }

    void AutoLog::frame(LogFrame &&data, Clock::time_point sent_at, const mark::PipelineOutput &out,
                        const mark::detector::FrameResult &marks,
                        const std::vector<mark::pose::TagObservation> &tags,
                        const mark::pose::PoseObservation *selected) noexcept
    {
        if (!recording())
            return;
        try
        {
            capture(data, out, marks, tags, selected);
            Row row{Kind::Frame, round_, sent_at};
            row.data = std::move(data);
            enqueue(std::move(row));
        }
        catch (const std::exception &)
        {
            enqueue({Kind::Error, round_, sent_at, 0, "frame snapshot failed"});
            active_ = false;
        }
    }

    void AutoLog::enqueue(Row &&row) noexcept
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            // 留最后一格通知后台收尾，主循环不等存储恢复。
            if (size_ == rows_.size())
            {
                // 前一轮尚未排空，新轮连开文件请求都放不下。
                ++skipped_;
                active_ = false;
                return;
            }
            if (size_ + 1 == rows_.size() && row.kind != Kind::End)
            {
                row.kind = Kind::Error;
                row.name = "queue full";
                active_ = false;
            }
            rows_[(head_ + size_) % rows_.size()] = std::move(row);
            ++size_;
        }
        ready_.notify_one();
    }

    void AutoLog::open(const Row &row)
    {
        writing_ = row.round;
        std::filesystem::create_directories(directory_);
        std::tm local{};
        localtime_r(&row.start, &local);
        char name[40];
        std::strftime(name, sizeof(name), "auto_%Y%m%d_%H%M%S", &local);
        for (unsigned n = 0; ; ++n)
        {
            const auto suffix = n ? "_" + std::to_string(n) : std::string{};
            const auto path = directory_ / (name + suffix + ".csv");
            file_ = std::fopen(path.c_str(), "wx");
            if (file_)
                break;
            if (errno != EEXIST)
                throw std::system_error(errno, std::generic_category(), "open");
        }
        char start[40];
        std::strftime(start, sizeof(start), "%Y-%m-%d %H:%M:%S", &local);
        if (std::fprintf(file_, "# version 1.0.10\n# start %s\n%s", start, snapshot_.c_str()) < 0)
            throw std::system_error(errno, std::generic_category(), "header");
        write(row, true);
    }

    void AutoLog::flush()
    {
        if (std::fflush(file_) || ::fsync(::fileno(file_)))
            throw std::system_error(errno, std::generic_category(), "flush");
    }

    void AutoLog::close()
    {
        if (!file_)
            return;
        flush();
        const int result = std::fclose(file_);
        file_ = nullptr;
        if (result)
            throw std::system_error(errno, std::generic_category(), "close");
    }

    void AutoLog::fail(const char *reason)
    {
        failed_ = writing_;
        if (file_)
            std::fclose(file_);
        file_ = nullptr;
        std::fprintf(stderr, "AUTO_LOG: %s\n", reason);
    }

    void AutoLog::run()
    {
        using namespace std::chrono_literals;
        auto next = Clock::now();
        for (;;)
        {
            Row row{};
            bool pending = false;
            unsigned skipped = 0;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                const auto ready = [&] { return stopping_ || size_ != 0; };
                if (file_)
                    ready_.wait_until(lock, next, ready);
                else
                    ready_.wait(lock, ready);
                skipped = std::exchange(skipped_, 0);
                if (size_)
                {
                    row = std::move(rows_[head_]);
                    head_ = (head_ + 1) % rows_.size();
                    --size_;
                    pending = true;
                }
                else if (stopping_)
                    break;
            }

            if (skipped)
                std::fprintf(stderr, "AUTO_LOG: queue full, skipped %u rounds\n", skipped);
            try
            {
                if (pending && row.kind == Kind::Begin)
                {
                    open(row);
                    next = Clock::now() + 1s;
                }
                if (pending && row.kind == Kind::Error && failed_ != row.round)
                {
                    writing_ = row.round;
                    fail(row.name);
                }
                if (pending && file_)
                {
                    write(row, false);
                    if (row.kind == Kind::End)
                        close();
                }
                if (file_ && Clock::now() >= next)
                {
                    flush();
                    next = Clock::now() + 1s;
                }
            }
            catch (const std::exception &error)
            {
                fail(error.what());
            }
        }
        try
        {
            close();
        }
        catch (const std::exception &error)
        {
            fail(error.what());
        }
    }

    void AutoLog::write(const Row &row, bool header)
    {
        // 列名和列值共用一份顺序。事件只填公共列，其他位置一律写 nan。
        const bool frame = row.kind == Kind::Frame;
        const auto &f = row.data;
        std::ostringstream line;
        line << std::setprecision(17);
        const auto col = [&](const char *name, const auto &value)
        {
            line << ',';
            if (header)
                line << name;
            else if (frame)
                line << value;
            else
                line << "nan";
        };
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
            row.time.time_since_epoch()).count();
        if (header)
            line << "row_type,time_us,event,from,to,reason";
        else
            line << (frame ? "frame" : "event") << ',' << us << ','
                 << (row.name ? row.name : "nan") << ',' << (row.from ? row.from : "nan") << ','
                 << (row.to ? row.to : "nan") << ',' << (row.reason ? row.reason : "nan");

        // 枚举顺序与动作、轮次及定位定义一致。
        static constexpr const char *actions[]{"Follow", "SearchRotate", "SearchLateral", "Align", "Backup"};
        static constexpr const char *zones[]{"None", "Opening", "Half", "Full", "Lateral"};
        static constexpr const char *states[]{"WaitWindow", "WaitAck", "WaitDelivered"};
        static constexpr const char *yaw[]{"nan", "Skipped", "Rejected", "Accepted"};
        const double na = std::nan("");
        const auto flag = [](std::optional<bool> v) { return v ? (*v ? "1" : "0") : "nan"; };
        const bool is_mark = f.target == adapter::Target::Mark;
        const bool follow = f.action == Action::Follow;
        static constexpr const char *rfid_legs[]{
            "Approach", "Wait", "Back", "Forward", "LongCenter", "Right", "Left", "LatCenter"};
        const bool check = is_mark && follow;
        const auto &p = f.current.target_position;
        const auto &v = f.current.target_velocity;
        const auto &goal = f.info.desired;
        const auto &w = f.conditions;
        const auto &a = f.projected.approach;
        const auto capped = f.limited.scaled(1);
        const auto &fb = f.feedback;

        col("frame_id", f.id);
        col("frame_us", f.stamp_us);
        col("dt_s", f.dt.value_or(na));
        col("stage", f.stage ? f.stage : "nan");
        col("target", is_mark ? "MARK" : "TAG");
        col("action", f.action ? actions[static_cast<int>(*f.action)] : "nan");
        col("measured", f.measured);
        col("track", !f.track ? "nan" : *f.track == mark::tracking::TrackState::Measured
                                        ? "Measured" : "Coasting");
        col("freshness_s", f.freshness.value_or(na));
        col("expired", f.expired);

        // 原图四角按检测器顺序输出。面积用四边形有向面积的绝对值。
        col("detections", f.detections);
        col("diagnostics", reasons(f.diagnostics));
        static constexpr const char *xs[]{"u0", "u1", "u2", "u3"};
        static constexpr const char *ys[]{"v0", "v1", "v2", "v3"};
        double twice_area = 0;
        for (std::size_t i = 0; i < 4; ++i)
        {
            col(xs[i], f.corners ? (*f.corners)[i].x : na);
            col(ys[i], f.corners ? (*f.corners)[i].y : na);
            if (f.corners)
                twice_area += (*f.corners)[i].cross((*f.corners)[(i + 1) % 4]);
        }
        col("area_px2", f.corners ? std::abs(twice_area) / 2 : na);
        col("pose_reason", f.pose_reason.empty() ? "nan" : f.pose_reason.c_str());
        const auto *pose = f.estimate ? &f.estimate->pose_ : nullptr;
        col("rx", pose ? pose->rvec_[0] : na);
        col("ry", pose ? pose->rvec_[1] : na);
        col("rz", pose ? pose->rvec_[2] : na);
        col("tx", pose ? pose->t_m_[0] : na);
        col("ty", pose ? pose->t_m_[1] : na);
        col("tz", pose ? pose->t_m_[2] : na);
        col("rmse_px", f.estimate ? f.estimate->rmse_px_ : na);
        col("nis", f.nis.value_or(na));
        col("track_events", reasons(f.track_events));
        col("x", p ? p->x : na);
        col("y", p ? p->y : na);
        col("rel_vx", v ? v->x : na);
        col("rel_vy", v ? v->y : na);
        col("phi", p && (p->x || p->y) ? std::atan2(p->y, p->x) : na);
        col("anchored", f.state.has_value());
        col("theta", f.state ? f.state->heading : na);
        col("d", f.state ? f.state->lateral_distance : na);
        col("d_valid", f.info.distance_valid);
        col("yaw", f.info.yaw.value_or(na));
        col("yaw_result", yaw[static_cast<int>(f.info.yaw_result)]);

        col("gyro_omega", f.gyro.value_or(na));
        col("car_vx", f.current.car_velocity.x);
        col("car_vy", f.current.car_velocity.y);
        col("car_omega", f.current.car_angular_velocity);
        col("omega_source", f.gyro ? "gyro" : fb ? "feedback" : "command");
        col("feedback_vx", fb ? fb->vx : na);
        col("feedback_vy", fb ? fb->vy : na);
        col("feedback_omega", fb ? fb->omega : na);
        col("feedback_age_s", f.feedback_age.value_or(na));

        // MARK 跟随复用窗口误差。RFID 使用本轮 TAG 实测或积分位置。
        const auto &g = goal.target_position;
        col("goal_x", g ? g->x : na);
        col("goal_y", g ? g->y : na);
        col("goal_heading", goal.target_heading.value_or(na));
        double ex = na, ey = na;
        if (check && w.error)
        {
            ex = w.error->x;
            ey = w.error->y;
        }
        else if (!is_mark && g && p)
        {
            ex = p->x - g->x;
            ey = p->y - g->y;
        }
        col("error_x", ex);
        col("error_y", ey);
        col("heading_error", f.hold_error ? *f.hold_error :
                             check ? w.heading_error.value_or(na)
                             : f.state && goal.target_heading
                                 ? controller::wrap_angle(f.state->heading - *goal.target_heading) : na);
        col("tick_vx", f.raw.velocity.x);
        col("tick_vy", f.raw.velocity.y);
        col("tick_omega", f.raw.angular_velocity);
        col("scan_omega", f.scan_omega);
        col("smooth_vx", f.smooth.velocity.x);
        col("smooth_vy", f.smooth.velocity.y);
        col("smooth_omega", f.smooth.angular_velocity);
        col("motion_vx", f.projected.motion.velocity.x);
        col("motion_vy", f.projected.motion.velocity.y);
        col("motion_omega", f.projected.motion.angular_velocity);
        col("recovery_vx", f.projected.recovery.x);
        col("recovery_vy", f.projected.recovery.y);
        col("limited_vx", capped.velocity.x);
        col("limited_vy", capped.velocity.y);
        col("limited_omega", capped.angular_velocity);
        col("bearing_scale", f.scale);
        col("cmd_vx", f.sent.velocity.x);
        col("cmd_vy", f.sent.velocity.y);
        col("cmd_omega", f.sent.angular_velocity);

        col("relative_speed", w.speed.value_or(na));
        col("x_ok", flag(w.x_ok));
        col("y_ok", flag(w.y_ok));
        col("heading_ok", flag(w.heading_ok));
        col("speed_ok", flag(w.speed_ok));
        col("deliverable", f.deliverable);
        col("window", check ? (f.window ? "1" : "0") : "nan");
        col("window_frames", f.window_frames);
        col("delivery_before", states[static_cast<int>(f.before)]);
        col("delivery_after", states[static_cast<int>(f.after)]);
        col("settled_before", f.settled);
        col("search_zone", zones[static_cast<int>(f.zone)]);
        col("last_side", f.last_side);
        col("edge_side", f.edge_side);
        col("edge_stop", f.edge_stop);
        col("sweep_s", f.sweep_s.value_or(na));
        col("active_recovery", f.active_recovery);
        col("d_pred", a ? a->distance : na);
        col("normal_cmd", a ? a->command_speed : na);
        col("normal_actual", a ? a->actual_speed : na);
        col("retreat", a ? a->retreat : na);
        col("odom_yaw", f.odom_yaw);
        col("rfid_leg", f.rfid_leg ? rfid_legs[static_cast<int>(*f.rfid_leg)] : "nan");
        line << '\n';
        const auto text = line.str();
        if (std::fwrite(text.data(), 1, text.size(), file_) != text.size())
            throw std::system_error(errno, std::generic_category(), "write");
    }
} // namespace app
