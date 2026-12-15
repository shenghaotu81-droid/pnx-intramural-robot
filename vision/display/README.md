# 显示库接口说明

## 定位

display 库是一个纯画画的渲染器：把 app 给的数据画到屏幕像素大小的透明叠加层，同时提交 NV21 视频底图。不做任何计算（不检测、不跟踪、不控制），不做任何判断（不决定画什么、不决定什么时候画）。调了就画，不调就不画。

- app 停止调用 `show()` 后就停止刷新。黑屏或关闭背光需要单独处理。
- 节流不是 display 的事：app 每 N 帧调一次 display，就是节流。

## 输入

`DisplayInput` 的字段与 app 传入的数据一一对应。app 把实际发送的速度指令填入 `command`，本轮收到 C 板 `0x0014` 速度反馈时才填 `actual`。串口库已将反馈换算成 m/s 和 rad/s。

```cpp
namespace display
{

    // 线速度 + 角速度。cmd 和 act 共用这个形状。
    struct Velocity
    {
        cv::Vec2d linear;   // vx, vy
        double angular;     // ω
    };

    struct DisplayInput
    {
        // 必填
        cv::Size frame_size;             // 原图有效尺寸，框和点使用此坐标系
        uint64_t frame_id;              // 帧号
        std::string mode;               // G3 状态名，如 "FOLLOW"
        Velocity command;               // 发给 C 板的速度（vx, vy, ω）
        double loop_hz;                 // 主循环频率，app 算好传进来

        // 可选：缺失时对应元素不画
        std::optional<std::array<cv::Point2f, 4>> target_quad;  // 当前目标四边形，2D 像素点，帧坐标
        std::optional<cv::Point2f> track_pixel;                 // 跟踪点像素，帧坐标
        std::optional<cv::Point2f> velocity_pixel;              // 速度箭头端点像素，帧坐标
        std::optional<std::string> track_state;                 // "MEASURED" 或 "COAST"
        std::optional<cv::Vec2d> target_position;               // 车体系目标位置 x, y，米
        std::optional<cv::Vec2d> target_velocity;               // 车体系目标速度 vx, vy，米/秒
        std::optional<Velocity> actual;                         // C 板实际速度（vx, vy, ω），0x0014 回传
    };

    class Display
    {
      public:
        // 打开默认屏的 NV21 视频层与同尺寸 BGRA 叠加层。
        Display();
        ~Display();
        Display(const Display &) = delete;
        Display &operator=(const Display &) = delete;

        // 在相机帧借用期内提交 NV21 视频与 BGRA 叠加层。
        void show(maix::pipeline::Frame &frame, const DisplayInput &input);

      private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };

    // 纯 OpenCV 按屏幕像素绘制，复用同一个 BGRA 画布。
    void render(const DisplayInput &input, cv::Mat &overlay);

}  // namespace display
```

## 行为

`show()` 用 MaixCDK 的 `Display::push(..., FIT_FILL)` 提交原生 NV21 帧，SDK 的 VPSS→VO 硬件链路将画面铺满。文字和图形画在独立的 BGRA 屏幕画布上，再提交到叠加层。

`render()` 清除上一帧叠加像素，按屏幕宽高与原图可见宽高之比分别缩放点和框。1440×1080 到 640×480 两轴均为 4/9，宽高比不同时画面仍铺满。画布上的文字、线宽、边距和颜色按原来的屏幕像素值绘制。

视频推帧错误通过 SDK `push()` 返回。当前 SDK 的叠加层 `show()` 调用由后端记录提交错误，其公开返回值可能仍是 `ERR_NONE`。[版本与源码核对](docs/display-review.md)

四边形和跟踪点各自独立绘制。箭头需要跟踪点和端点同时存在。缺跟踪状态、目标位置或目标速度时，文字的对应行留空，其余行保持原位。缺实际速度时，右下整块留空。

**app 侧的责任**：`track_pixel` 和 `velocity_pixel` 由 app 算好传进来（`cv::projectPoints`，K/dist 取自 `pipeline.pose_config()`，旋转和平移都是单位量——位置已经在相机系）。`loop_hz` 由 app 算好传进来（主循环迭代间隔，平滑后）。display 不做投影，不算频率。

## 布局

屏幕 640x480（MaixCAM-Pro 2.4 寸 IPS 电容触摸屏，见 Sipeed 官网）。四块文字全部贴边，中间画图形。左上贴上沿和左沿，右上贴上沿和右沿，左下贴下沿和左沿，右下贴下沿和右沿。

```
┌──────────────────────────────────────┐
│ frame 123 30Hz              cmd      │
│ MEASURED                    0.50     │
│ FOLLOW                      0.20     │
│                             0.10     │
│                                      │
│        绿框 + 橙点 + 橙箭头           │
│                                      │
│                             act      │
│                             0.40     │
│ p 0.50 0.20                 0.10     │
│ v 0.30 0.10                 0.05     │
└──────────────────────────────────────┘
```

各块的行顺序（写死，不可调）：

- 左上（状态），3 行：第 1 行 `frame <帧号> <Hz>Hz`；第 2 行跟踪状态（`MEASURED` 或 `COAST`）；第 3 行 mode（如 `FOLLOW`）。
- 右上（控制），4 行：第 1 行 `cmd`；第 2 行 vx；第 3 行 vy；第 4 行 ω。
- 左下（目标），2 行：第 1 行 `p <x> <y>`；第 2 行 `v <vx> <vy>`。
- 右下（实际），4 行：第 1 行 `act`；第 2 行 vx；第 3 行 vy；第 4 行 ω。
- 中间：绿框（当前目标四边形）、橙点（跟踪点，MARK 左上角 (0,0) 的投影）、橙箭头（从跟踪点出发，方向为目标表观运动）。

## 格式与单位

- 位置、速度、cmd、act 的数：2 位小数（如 `0.50`）。
- Hz：整数 + 后缀 `Hz`（如 `30Hz`）。
- frame_id：整数。
- 单位只写在本文档里，不上屏（Hz 除外）。位置单位米，速度单位米/秒，角速度单位弧度/秒，频率单位赫兹。x、y 的顺序固定为 x 在前、y 在后，不写轴字母，靠约定。
- 2 位小数填 desired 的最大取整误差 5mm，相对 500mm 跟随距离和 80mm MARK 可忽略，可直接照着屏幕上的数填配置。

## 绘制参数

这些是定死的常量，硬编码在 render.cpp 里，无配置文件：

| 项目 | 值 |
| --- | --- |
| 字体 | `cv::FONT_HERSHEY_SIMPLEX` |
| 字号 | fontScale 1.2，thickness 2 |
| 文字颜色 | 白 `{255,255,255,255}`（BGRA） |
| 目标四边形 | 绿 `{0,255,0,255}`，thickness 2 |
| 跟踪点 | 橙 `{0,180,255,255}`，圆半径 5，thickness 2 |
| 速度箭头 | 橙 `{0,180,255,255}`，thickness 2 |

字号 1.2 下，示例行 `frame 123 30Hz` 约 250px，右上 4 行块约占 480px 屏高的 29%，字高约 30px。实际行宽取决于内容，上板后实测可读性再确认。

不做半透明背景：叠加层是细线 + 角落文字，不挡图；真有遮挡问题再加。

## 构建

完整的 `display` 库随板端工程交叉编译（`maixcdk build`）。MaixCDK 调用位于实现文件中。笔记本可单独构建 `display_render_test`，验证纯 OpenCV 的 `render()`。[测试说明与运行命令](tests/README.md)
