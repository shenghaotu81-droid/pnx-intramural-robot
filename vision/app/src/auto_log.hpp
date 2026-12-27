// 正式入口的 Auto 逐帧记录。主循环只交付数值和本帧快照，后台独占文件。
#pragma once

#include "limits.hpp"
#include "round.hpp"
#include "serial/types.hpp"
#include "vision/pipeline.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace app
{
    // 只保存本帧用到的控制量。管线下一帧会复用缓存，角点和诊断须随行带走。
    struct LogFrame
    {
        std::uint64_t id{};
        std::int64_t stamp_us{};
        std::optional<double> dt;
        const char *stage = nullptr; // 对应执行动作的屏显名
        adapter::Target target{};
        std::optional<Action> action; // 进场直行由主程序给定，不走动作库
        bool measured{}, expired{};
        std::optional<double> freshness;

        std::size_t detections{};
        std::optional<std::array<cv::Point2d, 4>> corners;
        std::optional<mark::pose::PoseEstimate> estimate;
        std::string pose_reason;
        std::vector<std::string> diagnostics, track_events;
        std::optional<mark::tracking::TrackState> track;
        std::optional<double> nis;

        controller::CurrentState current{}; // 航向取定位 θ，平移和角速度含回退
        ActionInfo info{};
        std::optional<localization::State> state;
        std::optional<double> gyro, feedback_age;
        double odom_yaw{}; // 本轮相对车头角，rad
        std::optional<double> hold_error;
        std::optional<RfidLeg> rfid_leg;
        std::optional<serial::VelocityFeedback> feedback;

        controller::Command raw{}, smooth{}, sent{};
        double scan_omega{}, scale{};
        LimitedCommand projected{}, limited{};
        bool active_recovery{}, edge_stop{};

        DeliverWindow conditions{};
        bool deliverable{}, window{};
        int window_frames{}; // 首发清零前
        DeliverState before{}, after{};

        SearchZone zone{};
        double last_side{}, edge_side{};
        std::optional<double> sweep_s;
        int settled{}; // 本帧确认前的连续计数
    };

    class AutoLog
    {
      public:
        // 仅开启时读取配置原文并启动写线程。目录在首轮 Auto 时创建。
        AutoLog(bool enabled, const std::filesystem::path &config_dir,
                const char *directory = "/root/logs") noexcept;
        ~AutoLog();

        // 单个主循环调用。事件名、阶段和原因使用常量字符串。
        void begin(const char *from) noexcept;
        void end(const char *to) noexcept;
        void event(const char *name, const char *from = nullptr, const char *to = nullptr,
                   const char *reason = nullptr) noexcept;
        void frame(LogFrame &&data, Clock::time_point sent_at, const mark::PipelineOutput &out,
                   const mark::detector::FrameResult &marks,
                   const std::vector<mark::pose::TagObservation> &tags,
                   const mark::pose::PoseObservation *selected) noexcept;
        bool recording() const { return active_ && failed_ != round_; }

      private:
        enum class Kind { Begin, Frame, Event, End, Error };
        struct Row
        {
            Kind kind{};
            unsigned round{};
            Clock::time_point time{};
            std::time_t start{};
            const char *name{}, *from{}, *to{}, *reason{};
            LogFrame data{};
        };

        void enqueue(Row &&row) noexcept;
        void run();
        void open(const Row &row);
        void write(const Row &row, bool header);
        void flush();
        void close();
        void fail(const char *reason);

        // 固定容量，锁内仅移交记录，不读写磁盘。
        std::vector<Row> rows_;
        std::mutex mutex_;
        std::condition_variable ready_;
        std::thread worker_;
        std::size_t head_{}, size_{};
        bool stopping_ = false;
        unsigned skipped_ = 0; // 上轮积压期间未能开文件的轮数
        unsigned round_ = 0; // 主线程轮号
        bool active_ = false;
        std::atomic<unsigned> failed_{0};

        // 后台线程私有。旧轮写入失败不关闭新一轮。
        std::filesystem::path directory_;
        std::string snapshot_;
        std::FILE *file_ = nullptr;
        unsigned writing_ = 0;
    };
} // namespace app
