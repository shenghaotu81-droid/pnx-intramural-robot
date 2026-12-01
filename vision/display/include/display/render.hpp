// render() 声明（纯 OpenCV）
// render 函数声明
// render
#pragma once

#include <opencv2/core.hpp>

#include "display/display.hpp"

namespace display
{

    // 按屏幕像素绘制文字和线框。overlay 是复用的屏幕尺寸 BGRA 画布。
    // 纯 OpenCV，可在电脑上验证布局。Display::show() 内部调用。
    void render(const DisplayInput &input, cv::Mat &overlay);

} // namespace display
