// 通过发送回调记录实际帧、线程和单调时刻，不依赖串口设备。
#include "speed_sender.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <future>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace
{
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;
    using Command = serial::VelocityCommand;
    using app::SpeedSender;

    constexpr Command zero{};
    constexpr Command first{0.25, -0.5, 0.75};
    constexpr Command latest{-0.125, 0.375, -1.5};

    void check(bool ok, const char *message)
    {
        if (!ok)
            throw std::runtime_error(message);
    }

    bool same(Command a, Command b)
    {
        return a.vx == b.vx && a.vy == b.vy && a.omega == b.omega;
    }

    struct Frame
    {
        Command velocity;
        Clock::time_point time;
        std::thread::id thread;
    };

    class Recorder
    {
      public:
        std::size_t record(const Command &velocity)
        {
            const Frame frame{velocity, Clock::now(), std::this_thread::get_id()};
            std::lock_guard<std::mutex> lock(mutex_);
            frames_.push_back(frame);
            changed_.notify_one();
            return frames_.size();
        }

        bool wait_for(std::size_t count, std::chrono::milliseconds timeout = 2s)
        {
            std::unique_lock<std::mutex> lock(mutex_);
            return changed_.wait_for(lock, timeout, [&] { return frames_.size() >= count; });
        }

        std::vector<Frame> snapshot()
        {
            std::lock_guard<std::mutex> lock(mutex_);
            return frames_;
        }

      private:
        std::mutex mutex_;
        std::condition_variable changed_;
        std::vector<Frame> frames_;
    };

    void check_span(const Frame &start, const Frame &end, std::chrono::milliseconds low,
                    std::chrono::milliseconds high)
    {
        const auto elapsed = end.time - start.time;
        std::cout << "  elapsed " << std::chrono::duration<double, std::milli>(elapsed).count()
                  << " ms, expected [" << low.count() << ", " << high.count() << "] ms\n";
        check(elapsed >= low && elapsed <= high, "unexpected cadence");
    }

    void defaults()
    {
        Recorder log;
        SpeedSender sender([&](const Command &v) { log.record(v); });
        sender.stop();
        check(!log.wait_for(1, 45ms), "sent before start");
        sender.start();
        check(log.wait_for(9), "default sender stalled");
        sender.stop();
        const auto frames = log.snapshot();
        check_span(frames[0], frames[8], 250ms, 325ms); // 8 × 33 ms
        for (const auto &frame : frames)
        {
            check(same(frame.velocity, zero), "nonzero initial velocity");
            check(frame.thread != std::this_thread::get_id(), "sent on the caller thread");
            check(frame.thread == frames.front().thread, "multiple send threads");
        }
    }

    void expiry()
    {
        Recorder log;
        SpeedSender sender([&](const Command &v) { log.record(v); }, 10ms);
        const auto deadline = Clock::now() + 100ms;
        sender.set_velocity(first, deadline);
        sender.start();
        check(log.wait_for(1), "no initial command");

        // 主循环停更，发送线程仍按原节拍发零速。旧调用不传截止时刻时恢复长期有效。
        std::this_thread::sleep_until(deadline);
        const auto before = log.snapshot().size();
        check(log.wait_for(before + 3), "sender stopped on expiry");
        const auto expired = log.snapshot();
        sender.set_velocity(latest);
        check(log.wait_for(expired.size() + 3), "no fresh command after expiry");
        sender.stop();
        const auto frames = log.snapshot();
        check(same(frames.front().velocity, first), "valid command dropped");
        check(same(expired[before + 1].velocity, zero) && same(expired.back().velocity, zero),
              "expired command remained active");
        check(same(frames.back().velocity, latest), "stale deadline applied to next command");
    }

    void cadence_with_work()
    {
        Recorder log;
        SpeedSender sender([&](const Command &v)
        {
            log.record(v);
            std::this_thread::sleep_for(12ms);
        }, 25ms);
        sender.start();
        check(log.wait_for(11), "custom sender stalled");
        sender.stop();
        const auto frames = log.snapshot();
        // 若每次发送后再睡足 25 ms，十个间隔至少用 370 ms。
        check_span(frames[0], frames[10], 235ms, 330ms);
    }

    void updates_and_overrun()
    {
        Recorder log;
        std::promise<void> release;
        auto gate = release.get_future();
        bool released = false;
        bool stable = false;
        SpeedSender sender([&](const Command &v)
        {
            if (log.record(v) == 1)
            {
                released = gate.wait_for(2s) == std::future_status::ready;
                stable = same(v, first);
            }
        }, 20ms);
        sender.set_velocity(first);
        sender.start();
        check(log.wait_for(1), "no first frame");
        // 回调返回前连续覆盖，既检查锁的范围，也确定哪一拍必须读到最新值。
        sender.set_velocity(zero);
        sender.set_velocity(latest);
        std::this_thread::sleep_for(95ms);
        release.set_value();
        check(log.wait_for(6), "no frames after blocked callback");
        sender.stop();

        const auto frames = log.snapshot();
        check(released, "set_velocity blocked behind callback");
        check(stable && same(frames.front().velocity, first), "in-flight snapshot changed");
        for (std::size_t i = 1; i < frames.size(); ++i)
            check(same(frames[i].velocity, latest), "stale velocity after update");
        // 允许恢复时立刻发一帧，此后的四个间隔应恢复节拍，不能连发过期帧。
        check_span(frames[1], frames[5], 65ms, 160ms);
    }

    void lifecycle()
    {
        Recorder log;
        SpeedSender sender([&](const Command &v) { log.record(v); }, 15ms);
        sender.set_velocity(first);
        sender.start();
        sender.start();
        check(log.wait_for(3), "duplicate start stopped sender");
        sender.start();
        sender.stop();
        sender.stop();
        const auto count = log.snapshot().size();
        check(!log.wait_for(count + 1, 60ms), "sent after stop");

        sender.start();
        check(log.wait_for(count + 2), "could not restart");
        sender.stop();
        const auto frames = log.snapshot();
        for (std::size_t i = 0; i < frames.size(); ++i)
        {
            check(same(frames[i].velocity, first), "stop or restart changed velocity");
            if (i < count)
                check(frames[i].thread == frames[0].thread, "duplicate start created a thread");
        }
    }

    void first_frame()
    {
        Recorder log;
        SpeedSender sender([&](const Command &v) { log.record(v); }, 250ms);
        sender.start();
        check(log.wait_for(1, 180ms), "first frame waited a whole period");
        sender.stop();
    }

    void shutdown(bool explicit_stop)
    {
        Recorder log;
        std::atomic<bool> finished{false};
        {
            SpeedSender sender([&](const Command &v)
            {
                log.record(v);
                std::this_thread::sleep_for(50ms);
                finished.store(true);
            }, 10ms);
            sender.start();
            check(log.wait_for(1), "callback did not start");
            if (explicit_stop)
            {
                sender.stop();
                check(finished.load(), "stop returned before callback finished");
            }
        }
        check(finished.load(), "destructor returned before callback finished");
        check(!log.wait_for(log.snapshot().size() + 1, 45ms), "callback after destruction");
    }

    void exceptions()
    {
        Recorder log;
        std::promise<void> release;
        auto gate = release.get_future();
        SpeedSender sender([&](const Command &v)
        {
            const auto n = log.record(v);
            if (n == 1)
            {
                gate.wait_for(2s);
                throw std::runtime_error("simulated send error");
            }
            if (n == 2)
                throw 42; // 也覆盖非 std::exception 异常。
        }, 30ms);

        sender.set_velocity(first);
        sender.start();
        check(log.wait_for(1), "no first attempt");
        sender.set_velocity(latest);
        release.set_value();
        check(log.wait_for(4), "thread exited after exception");
        sender.stop();
        const auto frames = log.snapshot();
        check(same(frames[0].velocity, first), "unexpected initial command");
        for (std::size_t i = 1; i < frames.size(); ++i)
            check(same(frames[i].velocity, latest), "retried a stale command");
        // 两次异常若都误用创建线程时的 50 ms 等待，第三帧至少要等 100 ms。
        check_span(frames[0], frames[2], 50ms, 95ms);
    }

    Command encoded(int i)
    {
        return {double(i), -2.0 * i, 3.0 * i + 1};
    }

    void concurrent_updates()
    {
        Recorder log;
        SpeedSender sender([&](const Command &v) { log.record(v); }, 2ms);
        sender.set_velocity(encoded(0));
        sender.start();
        check(log.wait_for(1), "sender did not start");
        int written = 0;
        // 主线程分批写入，留出多个观测窗口。每一帧都须对应某次完整写入。
        for (int batch = 0; batch < 80; ++batch)
        {
            for (int i = 0; i < 2000; ++i)
                sender.set_velocity(encoded(++written));
            std::this_thread::sleep_for(1ms);
        }
        const auto count = log.snapshot().size();
        check(log.wait_for(count + 2), "final command was not sampled");
        sender.stop();
        const auto frames = log.snapshot();
        int changes = 0;
        double previous = 0;
        for (const auto &frame : frames)
        {
            const Command v = frame.velocity;
            check(v.vx >= previous && v.vx <= written, "out-of-order velocity");
            check(same(v, encoded(static_cast<int>(v.vx))), "torn velocity");
            if (v.vx != previous)
                ++changes;
            previous = v.vx;
        }
        check(changes >= 5, "too few distinct concurrent samples");
        check(same(frames.back().velocity, encoded(written)), "final command mismatch");
        std::cout << "  " << written << " writes, " << frames.size() << " frames, "
                  << changes << " observed changes\n";
    }
}

int main()
{
    const struct
    {
        const char *name;
        void (*run)();
    } cases[] = {
        {"default period and initial zero", defaults},
        {"command expiry and recovery", expiry},
        {"period with callback work", cadence_with_work},
        {"snapshot, latest update and overrun", updates_and_overrun},
        {"idempotent start/stop and restart", lifecycle},
        {"immediate first frame", first_frame},
        {"stop joins callback", [] { shutdown(true); }},
        {"destructor joins callback", [] { shutdown(false); }},
        {"send exceptions", exceptions},
        {"concurrent updates", concurrent_updates},
    };
    int failures = 0;
    for (const auto &test : cases)
    {
        try
        {
            test.run();
            std::cout << "[PASS] " << test.name << '\n';
        }
        catch (const std::exception &error)
        {
            ++failures;
            std::cerr << "[FAIL] " << test.name << " - " << error.what() << '\n';
        }
    }
    return failures == 0 ? 0 : 1;
}
