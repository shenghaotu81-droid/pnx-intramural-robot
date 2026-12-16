// Linux 主机启动失败回归。仅本测试进程拦截 pthread_create，正常启动仍创建真实线程。
#include "speed_sender.hpp"

#include <cerrno>
#include <chrono>
#include <dlfcn.h>
#include <future>
#include <iostream>
#include <pthread.h>
#include <stdexcept>
#include <system_error>

namespace
{
    using namespace std::chrono_literals;

    // 只影响调用 start() 的线程，不消耗系统资源来制造失败。
    using Clock = std::chrono::steady_clock;
    thread_local int errors[2]{};
    thread_local Clock::time_point times[2]{};
    thread_local int attempts = 0;

    void check(bool ok, const char *message)
    {
        if (!ok)
            throw std::runtime_error(message);
    }
}

extern "C" int pthread_create(pthread_t *thread, const pthread_attr_t *attributes,
                              void *(*entry)(void *), void *arg) noexcept
{
    const int index = attempts++;
    if (index < 2)
    {
        times[index] = Clock::now();
        if (errors[index] != 0)
            return errors[index];
    }
    static const auto create =
        reinterpret_cast<decltype(&pthread_create)>(dlsym(RTLD_NEXT, "pthread_create"));
    return create ? create(thread, attributes, entry, arg) : ENOSYS;
}

namespace
{
    void run(int first_error, int second_error)
    {
        std::promise<void> first;
        auto sent = first.get_future();
        bool notified = false;
        app::SpeedSender sender([&](const serial::VelocityCommand &)
        {
            if (!notified)
            {
                notified = true;
                first.set_value();
            }
        }, 5ms);

        errors[0] = first_error;
        errors[1] = second_error;
        attempts = 0;
        int caught = 0;
        try
        {
            sender.start();
        }
        catch (const std::system_error &e)
        {
            caught = e.code().value();
        }
        check(attempts == 2, "expected exactly two creation attempts");
        check(caught == second_error, "expected the result of the second attempt");
        const auto delay = times[1] - times[0];
        std::cout << "  retry after " << std::chrono::duration<double, std::milli>(delay).count()
                  << " ms\n";
        check(delay >= 50ms && delay < 250ms, "unexpected retry delay");

        if (caught)
        {
            check(sent.wait_for(0ms) == std::future_status::timeout, "sent after failed start");
            sender.start(); // 直接再启动，中间不调 stop()，验证运行标志确已回滚。
        }
        sender.start();
        check(attempts == (caught ? 3 : 2), "failed restart or duplicate start");
        check(sent.wait_for(2s) == std::future_status::ready, "no callback after successful start");
        sender.stop();
    }
}

int main()
{
    try
    {
        run(EAGAIN, 0);
        run(EPERM, 0);
        run(EAGAIN, EPERM);
        std::cout << "[PASS] retry, error propagation and restart\n";
    }
    catch (const std::exception &e)
    {
        std::cerr << "[FAIL] " << e.what() << '\n';
        return 1;
    }
}
