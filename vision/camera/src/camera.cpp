// 从同一 VPSS 组读取双路 NV21，直接借用 Y 平面交给管线。
#include "camera/camera.hpp"

#include <chrono>
#include <optional>
#include <stdexcept>
#include <string>

#include <cvi_buffer.h>
#include <cvi_sys.h>
#include <cvi_vb.h>
#include <cvi_vpss.h>
#include <maix_camera.hpp>
#include <maix_pipeline.hpp>

namespace camera
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        constexpr int group = 0; // MaixCAM 的 SDK 相机把 VI 绑定到 VPSS 组 0。

        void check_status(const char *operation, int status)
        {
            if (status != CVI_SUCCESS)
                throw std::runtime_error(std::string(operation) + ": " + std::to_string(status));
        }

        // 同时持有 VPSS 帧引用与按需映射的 Y 平面，归还顺序是先解除映射。
        class VpssFrame
        {
          public:
            explicit VpssFrame(int channel) : channel_(channel) {}
            VpssFrame(const VpssFrame &) = delete;
            VpssFrame &operator=(const VpssFrame &) = delete;
            ~VpssFrame() { release(); }

            void acquire()
            {
                const int status = CVI_VPSS_GetChnFrame(group, channel_, &frame_, 1000);
                if (status != CVI_SUCCESS)
                    throw std::runtime_error("CVI_VPSS_GetChnFrame(" + std::to_string(channel_) +
                                             "): " + std::to_string(status));
                acquired_ = true;
            }

            void release()
            {
                if (y_)
                {
                    CVI_SYS_Munmap(y_, info().u32Length[0]);
                    y_ = nullptr;
                }
                if (acquired_)
                {
                    CVI_VPSS_ReleaseChnFrame(group, channel_, &frame_);
                    acquired_ = false;
                }
            }

            cv::Mat gray(int width, int height)
            {
                const auto &f = info();
                // 只映射检测读取的平面，用驱动的 stride 跨过每行末尾的对齐数据。
                y_ = CVI_SYS_MmapCache(f.u64PhyAddr[0], f.u32Length[0]);
                return cv::Mat(height, width, CV_8UC1, y_, f.u32Stride[0]);
            }

            const VIDEO_FRAME_INFO_S &native() const { return frame_; }
            const VIDEO_FRAME_S &info() const { return frame_.stVFrame; }

          private:
            int channel_;
            VIDEO_FRAME_INFO_S frame_{};
            bool acquired_ = false;
            void *y_ = nullptr;
        };

        VPSS_CROP_INFO_S work_crop(int original_channel, const VPSS_CHN_ATTR_S &attr, int visible_width)
        {
            VPSS_CROP_INFO_S crop{};
            check_status("CVI_VPSS_GetChnCrop", CVI_VPSS_GetChnCrop(group, original_channel, &crop));
            if (!crop.bEnable)
            {
                VPSS_GRP_ATTR_S input{};
                check_status("CVI_VPSS_GetGrpAttr", CVI_VPSS_GetGrpAttr(group, &input));
                crop = {CVI_TRUE, VPSS_CROP_ABS_COOR, {0, 0, input.u32MaxW, input.u32MaxH}};
            }

            // SDK 把原图通道宽度向上对齐，旧采集从左侧保留配置宽度。
            // 把同一片可见视野反算到工作通道的输入侧，NV21 裁剪宽度取偶数。
            auto &rect = crop.stCropRect;
            const auto width = (rect.u32Width * visible_width / attr.u32Width) & ~1U;
            if (attr.bMirror)
                rect.s32X += rect.u32Width - width;
            rect.u32Width = width;
            return crop;
        }
    } // namespace

    struct Camera::Impl
    {
        CameraConfig config_;
        std::unique_ptr<maix::camera::Camera> camera_;
        std::optional<VpssFrame> original_;
        std::optional<VpssFrame> work_;
        std::optional<maix::pipeline::Frame> preview_;
        int work_channel_ = VPSS_INVALID_CHN;
        VB_POOL work_pool_ = VB_INVALID_POOLID;
        bool work_enabled_ = false;
        bool pool_attached_ = false;
        uint64_t frame_id_ = 0;

        void open_work_channel(int original_channel)
        {
            work_channel_ = (original_channel + 1) % camera_->get_ch_nums();
            // 配置同组的第二个输出，原有 VI 绑定和传感器由 SDK 主相机维护。
            VPSS_CHN_ATTR_S attr{};
            check_status("CVI_VPSS_GetChnAttr", CVI_VPSS_GetChnAttr(group, original_channel, &attr));
            const auto crop = work_crop(original_channel, attr, config_.width);
            attr.u32Width = config_.work_width;
            attr.u32Height = config_.work_height;
            attr.stAspectRatio.enMode = ASPECT_RATIO_NONE;
            check_status("CVI_VPSS_SetChnAttr(work)", CVI_VPSS_SetChnAttr(group, work_channel_, &attr));
            check_status("CVI_VPSS_SetChnCrop(work)", CVI_VPSS_SetChnCrop(group, work_channel_, &crop));

            VB_POOL_CONFIG_S pool{};
            pool.u32BlkSize = COMMON_GetPicBufferSize(attr.u32Width, attr.u32Height, PIXEL_FORMAT_NV21,
                                                     DATA_BITWIDTH_8, COMPRESS_MODE_NONE, 64);
            pool.u32BlkCnt = config_.buff_num;
            work_pool_ = CVI_VB_CreatePool(&pool);
            if (work_pool_ == VB_INVALID_POOLID)
                throw std::runtime_error("CVI_VB_CreatePool(work) failed");
            check_status("CVI_VPSS_AttachVbPool(work)", CVI_VPSS_AttachVbPool(group, work_channel_, work_pool_));
            pool_attached_ = true;

            // SDK 打开原图通道时已开始出帧。清掉单路启动时的队列，再从同一次组启动出两路。
            check_status("CVI_VPSS_StopGrp", CVI_VPSS_StopGrp(group));
            check_status("CVI_VPSS_DisableChn(original)", CVI_VPSS_DisableChn(group, original_channel));
            check_status("CVI_VPSS_EnableChn(original)", CVI_VPSS_EnableChn(group, original_channel));
            check_status("CVI_VPSS_EnableChn(work)", CVI_VPSS_EnableChn(group, work_channel_));
            work_enabled_ = true;
            check_status("CVI_VPSS_StartGrp", CVI_VPSS_StartGrp(group));
        }

        void release_frames()
        {
            preview_.reset();
            work_->release();
            original_->release();
        }

        void read_channels()
        {
            release_frames();
            original_->acquire();
            work_->acquire();
        }

        ~Impl()
        {
            preview_.reset();
            work_.reset();
            original_.reset();
            if (work_enabled_)
                CVI_VPSS_DisableChn(group, work_channel_);
            if (pool_attached_)
                CVI_VPSS_DetachVbPool(group, work_channel_);
            if (work_pool_ != VB_INVALID_POOLID)
                CVI_VB_DestroyPool(work_pool_);
        }
    };

    Camera::Camera(const CameraConfig &config) : impl_(std::make_unique<Impl>())
    {
        impl_->config_ = config;
        const char *stage = "camera open failed: ";
        try
        {
            constexpr auto format = maix::image::FMT_YVU420SP;
            impl_->camera_ = std::make_unique<maix::camera::Camera>(
                config.width, config.height, format, nullptr, config.fps, config.buff_num, true, false);
            const int original_channel = impl_->camera_->get_channel();

            stage = "camera work channel failed: ";
            impl_->open_work_channel(original_channel);
            impl_->original_.emplace(original_channel);
            impl_->work_.emplace(impl_->work_channel_);

            stage = "camera warmup failed: ";
            for (int i = 0; i < config.skip_frames; ++i)
                impl_->read_channels();
            impl_->release_frames();
        }
        catch (const std::exception &e)
        {
            throw std::runtime_error(std::string(stage) + e.what());
        }
    }

    Camera::~Camera() = default;

    Frame Camera::read()
    {
        try
        {
            impl_->read_channels();
            const auto &config = impl_->config_;
            auto work = impl_->work_->gray(config.work_width, config.work_height);
            auto original = impl_->original_->gray(config.width, config.height);

            // VO 和精修用同一片可见像素。只改预览描述符的逻辑宽度，保留物理地址和 stride。
            auto native = impl_->original_->native();
            native.stVFrame.u32Width = config.width;
            native.stVFrame.u32Height = config.height;
            native.stVFrame.s16OffsetRight = 0;
            native.stVFrame.s16OffsetBottom = 0;
            impl_->preview_.emplace(&native, false, "vpsschn,0," + std::to_string(impl_->camera_->get_channel()));

            const auto elapsed = Clock::now().time_since_epoch();
            const auto timestamp_us = std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
            return {work, original, &*impl_->preview_, impl_->frame_id_++, timestamp_us};
        }
        catch (const std::exception &e)
        {
            impl_->release_frames();
            throw std::runtime_error(std::string("camera read failed: ") + e.what());
        }
    }

} // namespace camera
