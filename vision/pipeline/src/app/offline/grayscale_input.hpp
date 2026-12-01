#pragma once

#include <opencv2/imgproc.hpp>

namespace mark::offline
{
    // 离线回放复用图像缓冲。先缩 BGR 再转工作图灰度，保持原粗检的像素舍入。
    class GrayscaleInput
    {
      public:
        cv::Mat work;
        cv::Mat original;

        void prepare(const cv::Mat &bgr, cv::Size work_size)
        {
            cv::resize(bgr, work_bgr_, work_size);
            cv::cvtColor(work_bgr_, work, cv::COLOR_BGR2GRAY);
            cv::cvtColor(bgr, original, cv::COLOR_BGR2GRAY);
        }

      private:
        cv::Mat work_bgr_;
    };
}
