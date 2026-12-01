// Display::show() 实现：硬件缩放 NV21 视频层，另画一层 BGRA 叠加。
#include "display/display.hpp"

#include <stdexcept>
#include <string>

#include <maix_display.hpp>
#include <maix_err.hpp>
#include <maix_image.hpp>

#include "display/render.hpp"

namespace display
{

    struct Display::Impl
    {
        // FIT_FILL 让视频铺满逻辑屏，与原来的全画面坐标比例一致。
        maix::display::Display video{-1, -1, maix::image::FMT_YVU420SP};
        std::unique_ptr<maix::display::Display> osd{video.add_channel()};
        cv::Mat overlay = cv::Mat(osd->height(), osd->width(), CV_8UC4);
    };

    Display::Display()
    {
        try
        {
            impl_ = std::make_unique<Impl>();
        }
        catch (const std::exception &e)
        {
            throw std::runtime_error(std::string("display open failed: ") + e.what());
        }
    }

    Display::~Display() = default;

    void Display::show(maix::pipeline::Frame &frame, const DisplayInput &input)
    {
        const auto fit = maix::image::FIT_FILL;
        maix::err::check_raise(impl_->video.push(&frame, fit), "display video push failed");

        // 用 BGRA8888 浅包装叠加缓冲，不触碰 NV21 视频像素。
        auto &overlay = impl_->overlay;
        render(input, overlay);
        maix::image::Image img(overlay.cols, overlay.rows, maix::image::FMT_BGRA8888,
                               overlay.data, overlay.total() * overlay.elemSize(), false);
        maix::err::check_raise(impl_->osd->show(img, fit), "display overlay show failed");
    }

} // namespace display
