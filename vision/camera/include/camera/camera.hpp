// Camera 类声明
// Camera
#pragma once

#include <cstdint>
#include <memory>

#include <opencv2/core.hpp>

#include "camera/config.hpp"

namespace maix::pipeline { class Frame; }

namespace camera
{

    struct Frame
    {
        // 借用 Camera 当前帧的像素，尺寸同配置。Mat 浅拷贝共享这段借用期。
        // 下一次 read() 开始（包括读取失败）或 Camera 析构时失效；跨此边界请提前 clone()。
        cv::Mat work_gray;     // CV_8UC1，工作通道的 Y 平面
        cv::Mat original_gray; // CV_8UC1，原图通道的 Y 平面
        maix::pipeline::Frame *preview; // 原图的 NV21 原生描述符，供显示直送
        uint64_t frame_id;    // 从 0 开始，每帧 +1
        int64_t timestamp_us; // 单调时钟，微秒
    };

    class Camera
    {
      public:
        // SDK 相机构造、VPSS 配置或预热失败抛 std::runtime_error，信息包含阶段和原因。
        explicit Camera(const CameraConfig &config);
        // 析构函数，声明在头文件、定义在 .cpp；pimpl 的原因：析构时要 delete Impl，必须在 Impl 完整定义的地方
        ~Camera();
        // 禁止拷贝构造和拷贝赋值。Camera 独占一个 Impl，不能复制，也顺带禁了移动（不会自动生成）（“一处拥有、不可复制”的对象）
        Camera(const Camera &) = delete;
        Camera &operator=(const Camera &) = delete;

        // 阻塞读取同一 VPSS 组的两个输出。取帧失败抛 std::runtime_error。
        Frame read();

      private:
        // Impl 独占相机及两路 VPSS 帧，头文件仅前置声明预览类型。
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };

} // namespace camera
