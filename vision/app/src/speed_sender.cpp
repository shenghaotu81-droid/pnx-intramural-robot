// SpeedSender 实现，接口见 include/speed_sender.hpp。
#include "speed_sender.hpp"

#include <utility>

namespace app
{
    SpeedSender::SpeedSender(SendFunction send, std::chrono::milliseconds period)
        : send_(std::move(send)), period_(period)
    {
    }

    SpeedSender::~SpeedSender()
    {
        stop();
    }

    void SpeedSender::start()
    {
        if (running_.exchange(true))
        {
            return;
        }

        constexpr int max_attempts = 2;
        for (int attempt = 1; attempt <= max_attempts; ++attempt)
        {
            try
            {
                thread_ = std::thread(&SpeedSender::run, this);
                return;
            }
            catch (...)
            {
                if (attempt == max_attempts)
                {
                    running_.store(false);  // 创建失败，允许调用方再次启动。
                    throw;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        }
    }

    void SpeedSender::stop()
    {
        running_.store(false);
        if (thread_.joinable())
        {
            thread_.join();
        }
    }

    void SpeedSender::set_velocity(const serial::VelocityCommand &velocity,
                                   std::chrono::steady_clock::time_point valid_until)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        velocity_ = velocity;
        valid_until_ = valid_until;
    }

    void SpeedSender::run()
    {
        auto next = std::chrono::steady_clock::now();
        while (running_.load())
        {
            serial::VelocityCommand velocity{};
            {
                std::lock_guard<std::mutex> lock(mutex_);
                // 过期时沿用本拍的零初值。重复发送不延长命令有效期。
                if (std::chrono::steady_clock::now() < valid_until_)
                    velocity = velocity_;
            }  // 作用域块，控制锁的生命周期，避免发送阻塞期间持有锁。
            try
            {
                send_(velocity);
            }
            catch (...)
            {
                // 发送失败等下一拍重试，速度是状态不是事件。
            }

            next += period_;
            const auto now = std::chrono::steady_clock::now();
            if (next < now)
            {
                next = now;  // 落后太多就重置节拍，不追赶补发。
            }
            std::this_thread::sleep_until(next);
        }
    }
}  // namespace app
