// 借用输入灰度图，记录工作图到原图的映射。
#include "preprocess/preprocess.hpp"

namespace mark::detector
{
    PreparedFrame preprocess(const FrameInput &frame, const PreprocessConfig &config)
    {
        PreparedFrame prepared;
        prepared.image_ = frame.work_gray_;
        prepared.original_image_ = frame.original_gray_;

        // 这个阈值用于原图角片。工作图分割使用单独的几何阈值。
        prepared.original_white_threshold_ = config.threshold_;

        // 记录工作图与原图的尺寸比，供像素中心换算。
        prepared.scale_x_ = static_cast<double>(frame.work_gray_.cols) / frame.original_gray_.cols;
        prepared.scale_y_ = static_cast<double>(frame.work_gray_.rows) / frame.original_gray_.rows;

        return prepared;
    }
}
