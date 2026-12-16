// 速度发送线程：按固定周期把最新速度交给注入的发送函数。
#pragma once

#include "serial/types.hpp"

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <thread>

namespace app
{
    class SpeedSender
    {
      public:
        using SendFunction = std::function<void(const serial::VelocityCommand &)>;

        // send 为发送一帧速度的函数；period 为发送周期，默认 33 ms（约 30 Hz）。
        explicit SpeedSender(SendFunction send,
                             std::chrono::milliseconds period = std::chrono::milliseconds(33));
        ~SpeedSender();

        SpeedSender(const SpeedSender &) = delete;
        SpeedSender &operator=(const SpeedSender &) = delete;

        // 启动发送线程。重复调用无副作用。
        void start();

        // 停止发送线程并等待退出。重复调用无副作用。
        void stop();

        // 更新当前速度，下一帧生效。任意线程可调用。
        void set_velocity(const serial::VelocityCommand &velocity);

      private:
        void run();

        SendFunction send_;
        std::chrono::milliseconds period_;

        std::mutex mutex_;
        serial::VelocityCommand velocity_{0.0, 0.0, 0.0};  // 共享速度，主线程写，发送线程读

        std::thread thread_;
        std::atomic<bool> running_{false};
    };
}  // namespace app
