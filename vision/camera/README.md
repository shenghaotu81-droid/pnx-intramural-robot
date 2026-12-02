# 相机库接口说明

## 定位

camera 库通过 MaixCDK 打开相机，在同一 VPSS 组配置两路 NV21 输出，管理帧借用和归还。

## 输出

应用把 `work_gray`、`original_gray` 和帧戳传给 `Pipeline::process`，把原图的 `preview` 交给显示库保留彩色预览。两个 Mat 直接借用各通道的 Y 平面。

```cpp
namespace camera {

struct Frame {
    cv::Mat work_gray;     // CV_8UC1，工作图 Y 平面
    cv::Mat original_gray; // CV_8UC1，原图 Y 平面
    maix::pipeline::Frame *preview; // 借用原图的 NV21 描述符
    uint64_t frame_id;      // 每个相机实例从 0 开始，每次成功读帧加 1
    int64_t timestamp_us;   // 单调时钟，微秒
};

class Camera {
public:
    explicit Camera(const CameraConfig& config);
    Frame read();  // 每路各阻塞取一次，失败抛 std::runtime_error
};

}  // namespace camera
```

## 行为

构造时打开 SDK 原图通道，再在同组添加工作通道，继承原图的帧率和方向。工作图按原图可见视野配置硬件裁剪。清掉原图单路启动时的队列，两路从同一个组启动，预热帧同时取用并归还。打开、配置和预热失败以 `std::runtime_error` 报告阶段及原因，预热帧不计入 `frame_id`。

每次 `read()` 在两个通道各执行一次 `CVI_VPSS_GetChnFrame`。Mat 用配置的可见宽高和驱动的 Y 行步长构造，1440 的有效宽与 1472 的缓冲宽可并存。原图灰度和硬件预览使用相同的可见区域。`timestamp_us` 是读取完成时的单调时钟。

**借用期限。** `Frame` 的两个 Mat、浅拷贝和原生预览描述符在下次 `read()` **开始时**或所属 Camera 析构时失效，以先发生者为准，即便这次读取随后抛出异常。顺序主循环应先处理完当前帧再读。跨帧保存灰度像素时须在借用期内调用对应 Mat 的 `clone()`。原生预览在借用期内提交。

**读取失败由 app 处理。** 驱动取帧或映射失败时，`read()` 归还已经取到的帧并抛出 `std::runtime_error`。失败不消耗帧号。app 可继续读取或按连续失败次数退出。新实例首个成功帧的帧号为 0。

两路在 VPSS 中由同一输入派生。驱动分通道出队，单路缺缓冲时存在独立丢帧的可能。现行路径靠同组配置同时启动，板测记录两路 TimeRef 检查实际同步。 [VPSS 与显示实现报告](../docs/performance/implementation/maixcam-pro-vpss-vo.md)

## 配置 camera.yaml

字段（缺字段留结构体默认值，缺文件抛错），加载器在库里：

| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| width | 1440 | |
| height | 1080 | |
| work_width | 832 | VPSS 粗检工作图宽 |
| work_height | 624 | VPSS 粗检工作图高 |
| fps | 30 | 两路请求值，实测帧率取决于采集和处理 |
| buff_num | 1 | 延时最低，读最新帧 |
| skip_frames | 10 | 启动时丢 10 帧（约 1/3 秒），等自动曝光收敛 |

## 构建

只编给板子用：笔记本上交叉编译（`maixcdk build`），出板子用的 RISC-V 可执行文件，检查就是交叉编译能不能通过。不编 x86 给笔记本跑的那份。MaixCDK 调用位于实现文件。板端工程已有的 `vision` 和 `sophgo-middleware` 依赖提供 VPSS 和缓存映射接口。
