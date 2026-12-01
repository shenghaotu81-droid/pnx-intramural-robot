// 相机库配置
// CameraConfig
#pragma once

namespace camera
{

    struct CameraConfig
    {
        int width = 1440;              // 图像宽，px
        int height = 1080;             // 图像高，px
        int work_width = 832;          // 粗检工作图宽，px
        int work_height = 624;         // 粗检工作图高，px
        double fps = 30;               // 两路共用的请求帧率，fps
        int buff_num = 1;              // 缓冲帧数，1 延时最低
        int skip_frames = 10;          // 启动时丢帧数，等自动曝光收敛
    };

} // namespace camera
