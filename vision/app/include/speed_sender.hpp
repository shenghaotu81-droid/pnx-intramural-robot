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

        // send 发送一帧速度，调用方保证 period > 0，默认 33 ms（约 30 Hz）。
        // 回调引用的对象须存活至线程退出。回调内不得停止或销毁本对象。
        explicit SpeedSender(SendFunction send,
                             std::chrono::milliseconds period = std::chrono::milliseconds(33));
        ~SpeedSender();

        SpeedSender(const SpeedSender &) = delete;
        SpeedSender &operator=(const SpeedSender &) = delete;

        // 由调用方串行管理启停和析构。运行中重复启动无副作用。
        // 创建线程失败时等待 50 ms 重试一次。再次失败时恢复停止状态并抛出异常。
        void start();

        // 等待发送线程退出，包括尚未返回的回调。重复停止无副作用，保留当前速度。
        void stop();

        // 任意线程可更新整组速度和截止时刻。默认长期有效，过期后每拍发送零速。
        // 已取出的帧不受后续更新影响。
        void set_velocity(const serial::VelocityCommand &velocity,
                          std::chrono::steady_clock::time_point valid_until =
                              std::chrono::steady_clock::time_point::max());

      private:
        void run();

        SendFunction send_;
        std::chrono::milliseconds period_;

        std::mutex mutex_;
        serial::VelocityCommand velocity_{0.0, 0.0, 0.0};  // 共享速度，主线程写，发送线程读
        std::chrono::steady_clock::time_point valid_until_{}; // 与速度在同一把锁内更新

        std::thread thread_;
        std::atomic<bool> running_{false};
    };
}  // namespace app
