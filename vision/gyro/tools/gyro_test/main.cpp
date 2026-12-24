// 板载陀螺测试：启动静止校准，显示角速度和不回绕的积分角度。
#include "gyro/config_loader.hpp"
#include "gyro/gyro.hpp"

#include <maix_basic.hpp>
#include <maix_display.hpp>
#include <maix_image.hpp>

#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <optional>
#include <thread>

namespace
{
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;

    // 优先使用正式程序在板上的配置，首次安装也可直接用随包模板。
    std::filesystem::path config_path()
    {
        const std::filesystem::path installed("/root/config/gyro.yaml");
        if (std::filesystem::exists(installed))
            return installed;
        return std::filesystem::path(maix::app::get_app_path("gyro_test")) / "config/gyro.yaml";
    }

    void show_reading(maix::display::Display &screen, maix::image::Image &canvas,
                      std::optional<double> omega, double angle)
    {
        char rate_text[64] = "read failed";
        char angle_text[64];
        if (omega)
            std::snprintf(rate_text, sizeof(rate_text), "%+.3f rad/s", *omega);
        std::snprintf(angle_text, sizeof(angle_text), "%+.3f rad", angle);

        canvas.draw_rect(0, 0, canvas.width(), canvas.height(), maix::image::COLOR_BLACK, -1);
        canvas.draw_string(16, 24, "Angular velocity", maix::image::COLOR_WHITE, 1.4);
        canvas.draw_string(16, 56, rate_text, maix::image::COLOR_WHITE, 2.0);
        canvas.draw_string(16, 124, "Accumulated angle", maix::image::COLOR_WHITE, 1.4);
        canvas.draw_string(16, 156, angle_text, maix::image::COLOR_WHITE, 2.0);
        maix::err::check_raise(screen.show(canvas), "GYRO_TEST_DISPLAY");
    }

    void run()
    {
        maix::display::Display screen;
        maix::image::Image canvas(320, 240, maix::image::FMT_RGB888, maix::image::COLOR_BLACK);
        canvas.draw_string(16, 84, "Calibrating", maix::image::COLOR_WHITE, 2.0);
        canvas.draw_string(16, 124, "Keep the robot still", maix::image::COLOR_WHITE, 1.4);
        maix::err::check_raise(screen.show(canvas), "GYRO_TEST_DISPLAY");

        gyro::Gyro device(gyro::load_gyro_config(config_path()));
        device.calibrate();

        double angle = 0.0;
        std::optional<double> previous;
        auto previous_time = Clock::now();
        auto next_display = previous_time;

        while (!maix::app::need_exit())
        {
            const auto omega = device.read();
            const auto now = Clock::now();
            // 首个读数从零角开始。仅在连续读到两次时积分，缺测保留角度。
            if (previous && omega)
            {
                const double dt = std::chrono::duration<double>(now - previous_time).count();
                angle += (*previous + *omega) * 0.5 * dt;
            }
            previous = omega;
            previous_time = now;

            // 采样和显示分开走节拍，以实际采样间隔积分。
            if (now >= next_display)
            {
                show_reading(screen, canvas, omega, angle);
                next_display = now + 100ms;
            }
            std::this_thread::sleep_until(now + 10ms);
        }
    }
} // namespace

int main()
{
    maix::sys::register_default_signal_handle();
    try
    {
        run();
        return 0;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "GYRO_TEST_FAILED: %s\n", error.what());
        return 1;
    }
}
