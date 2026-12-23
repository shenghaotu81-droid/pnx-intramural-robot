# 串口库接口说明

## 定位

serial 库是视觉侧（MaixCam）与控制板（STM32）之间的串口通信：按协议 v0.5（`protocol/Serial-Communication-Protocol-v0.5.md`）收发消息。只做传输 + 表驱动编解码，不做判断（状态机、ACK 失败后的决策在 G3）。

链路：UART1，115200 8N1，无流控。帧格式 `9 + n` 字节：帧头（5 B：SOF 0xA5、data_length 2 B 小端 ≤64、seq 1 B、CRC8 1 B）+ cmd_id（2 B 小端）+ data（n B）+ CRC16（2 B 小端）。

## 消息总表

| cmd_id | 方向 | 数据长度 | 功能 | 发送频率 |
| ------ | ------- | ---- | ---- | --------- |
| 0x0001 | 视觉 → 控制 | 12 | 速度指令 | 30 Hz（名义） |
| 0x0002 | 视觉 → 控制 | 1 | 动作指令 | 事件触发 |
| 0x0003 | 视觉 → 控制 | 3 | ACK | 收到后回 |
| 0x0011 | 控制 → 视觉 | 1 | 模式切换 | 事件触发 |
| 0x0012 | 控制 → 视觉 | 3 | ACK | 收到后回 |
| 0x0013 | 控制 → 视觉 | 1 | 事件上报 | 事件触发 |
| 0x0014 | 控制 → 视觉 | 6 | 速度反馈 | 30 Hz（名义） |

## 消息类型

类型按协议 §4 的表 1:1 定义：一个消息一个类型，字段名/顺序/含义全对上。命名空间 `serial`。

```cpp
namespace serial {

// 0x0001 速度指令（视觉 → 控制）。车体系（x 前、y 左、z 上），ω 逆时针为正。
struct VelocityCommand {
    double vx;     // m/s
    double vy;     // m/s
    double omega;  // rad/s
};

// 0x0002 动作指令（视觉 → 控制）。payload 就是这一个字节。
enum class Action : uint8_t {
    Deliver = 1,  // 投放
    Stop = 2,     // 立即停止移动
};

// 0x0003 / 0x0012 ACK。cmd_id 是被确认消息的 cmd_id，ack_seq 是它的 seq。
// 库内用（0x0003 由库自动回，0x0012 由库内部匹配），app 不直接发。
struct Ack {
    uint16_t cmd_id;
    uint8_t ack_seq;
};

// 0x0011 模式切换（控制 → 视觉）。
enum class Mode : uint8_t {
    Manual = 0,  // 手动
    Auto = 1,    // 进入自动（RFID 触发）
    Fault = 2,   // 控制故障
};

// 0x0013 事件上报（控制 → 视觉）。
enum class Event : uint8_t {
    Deliverable = 1,   // 已夹住可投放
    CannotDeliver = 2, // 不能投放
    Delivered = 3,     // 投放完成
};

// 0x0014 速度反馈（控制 → 视觉）。已换算：vx、vy ×0.0001 → m/s，ω ×0.001 → rad/s。
struct VelocityFeedback {
    double vx;     // m/s，编码器实测
    double vy;     // m/s，编码器实测
    double omega;  // rad/s，编码器实测，逆时针为正
};

// poll() 返回的消息（一个口子）。
struct ModeChanged { Mode mode; };
struct EventReported { Event event; };
struct ActionAcked { Action action; };
struct ActionFailed { Action action; };

using Message = std::variant<ModeChanged, EventReported, VelocityFeedback, ActionAcked, ActionFailed>;

}  // namespace serial
```

## Serial 类

```cpp
namespace serial {

class Serial {
public:
    explicit Serial(const SerialConfig& config);
    ~Serial();
    Serial(const Serial&) = delete;
    Serial& operator=(const Serial&) = delete;

    // 发 0x0001 速度指令，无 ACK。调用方保证发送频率不低于 20 Hz。
    void send_velocity(const VelocityCommand& command);

    // 发 0x0002 动作指令，启动可靠发送（等 ACK，重发由 update() 驱动）。
    // 只跟踪一个待确认动作，调用方须等上一个动作确认、失败或取消后再发下一个。
    void send_action(Action action);

    // 轮询一条消息。串口无待收字节时直接处理缓存，无消息返回 std::nullopt。
    // 收到 0x0011 / 0x0013 时自动回 0x0003 ACK。
    std::optional<Message> poll();

    // 建议每轮先用 poll() 处理已到的 ACK，再调用 update() 驱动 0x0002 重发。
    // 默认 50 ms 超时，最多重发 3 次，可配。
    void update();

    // 取消当前动作的 ACK 等待和后续重发，无待确认动作时无操作。
    // 只在本地生效，不撤回已发指令，不上报失败，保留已排队的消息。
    void cancel_pending_action();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace serial
```

## 行为

**构造。**先把 A18、A19 的引脚功能切到 UART1_RX、UART1_TX（SDK 默认记录为 GPIO / UART1_RTS），再用配置的 device 和 baudrate 打开 UART（8N1，无流控）。pinmap API 报错、打开失败和空 device 均抛 `std::runtime_error`。MaixCDK 的 UART 只出现在 serial.cpp，头文件不 include MaixCDK。

**跨线程调用。** 同一实例的 `send_velocity()`、`send_action()`、`poll()`、`update()` 和 `cancel_pending_action()` 可从不同线程调用。每次调用持有同一把互斥锁，覆盖 UART 读写、解析、消息队列、发送序号、动作确认和去重状态。调用方应在构造完成后再共享实例，析构前先结束所有调用。

锁只保证单次调用互斥。UART 读写期间其他调用可能等待，多次调用的先后顺序由调用方协调。若要先处理到达的 ACK 再判断重发，可像[板端视觉 App](../app/tools/app-test/src/main.cpp#L109-L121) 一样，在同一线程反复调用 `poll()` 直到返回空值，再调用 `update()`。

**send_velocity。**把 `VelocityCommand` 按 §4.1 编成 0x0001 帧（vx、vy、ω 转 float32，小端），写 UART。无 ACK，不等回包。写失败抛 `std::runtime_error`。当前 SDK 的 Linux 后端会返回正错误码，详见 [板端审核报告](docs/serial-review.md)。调用方保证发送频率不低于 20 Hz（协议约束；控制侧 100 ms 收不到速度帧就清零、进入 relax）。

**send_action。**把 action 编成 0x0002 帧，记下 seq，发一帧，开始等 ACK。重发不由 `send_action` 做，由 `update()` 做。库内只跟踪一个待确认动作。新动作发送成功会覆盖原来的待确认记录。即使分线程发送，也要等 `poll()` 交付 `ActionAcked`、`ActionFailed` 或主动取消待确认动作后再发下一个动作。

**cancel_pending_action()。** 只清本地待确认标志，停止等 ACK 和后续重发。无待确认动作时无操作。取消不发帧、不消耗序号、不产生动作结果，已入队的消息照常交付。已发指令无法撤回。需要取消时，在同一线程处理完相应消息就调用，再驱动 `update()`。迟到的 ACK 仍按当前待确认动作的 cmd_id 和 seq 匹配。

**update()。** 每轮检查待确认的 0x0002 是否超时。默认每隔至少 50 ms（`ack_timeout_ms`）仍未匹配 ACK 时，按原 seq 重发原帧，最多重发 3 次（`max_retries`）。最后一次重发后再超时，`update()` 将 `ActionFailed` 放进队列，交给 `poll()` 返回。`update()` 不读串口，不发速度。

**poll()。**先交付已排队的消息，再用 `available(0)` 查 UART 待收字节。有数据时按已到达字节数读取，单次最多 256 字节。空接收跳过 SDK 读取，解析器继续处理缓存中的连包或等待下次收到剩余字节。每次调用最多返回一条消息，没有完整消息返回 `std::nullopt`。 [空读优化及环回验证](../docs/performance/implementation/maixcam-pro-poll-contour-move.md)

- 收到 0x0011 → 回 0x0003 ACK，返回 `ModeChanged`。
- 收到 0x0013 → 回 0x0003 ACK，返回 `EventReported`。
- 收到 0x0014 → 返回 `VelocityFeedback`（已换算成 m/s、rad/s）。
- 收到 0x0012 → 若 cmd_id 是 0x0002 且 ack_seq 对上待确认的动作，返回 `ActionAcked`；对不上则丢弃。
- 对 0x0011、0x0013 分别记住上次的 `(seq, data)`。两项都相同的重发只回 ACK，值不同的同序号帧照常上报。完全碰撞的限制见协议 §5。
- 坏 CRC、`data_length > 64` 的帧丢弃，解析器回到等 SOF。
- 未知 cmd_id 按 `data_length` 跳过（CRC16 通过后）。
- 动作结果（`ActionAcked` / `ActionFailed`）与收到的消息走同一个交付队列。已入队的 `ActionFailed` 优先于尚未处理的串口帧返回。

**错误。**构造、UART 读写失败和配置文件无法打开时抛 `std::runtime_error`，由 app 接住处理。OpenCV 解析配置失败时可直接抛 `cv::Exception`。坏帧不抛（协议层已定义丢弃行为）。

**调用方责任。**应用负责及时轮询、每轮驱动重发、维持至少 20 Hz 的速度发送频率，并保证同时最多有一个待确认动作。应用根据控制器输出、模式和量测时效组装 `VelocityCommand`。

## 配置 serial.yaml

字段（缺字段留结构体默认值，缺文件抛错），加载器在库里：

| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| device | "/dev/ttyS1" | UART1 |
| baudrate | 115200 | 8N1（数据位/停止位/校验/流控固定，按协议 §1） |
| ack_timeout_ms | 50 | 协议 §5，ACK 超时 |
| max_retries | 3 | 协议 §5，0x0002 最多重发 3 次 |

```yaml
%YAML:1.0
---
device: "/dev/ttyS1"
baudrate: 115200
ack_timeout_ms: 50
max_retries: 3
```

`serial/config_loader.hpp` 声明了 `serial::SerialConfig serial::load_serial_config(const std::filesystem::path &path)`。启动时调用 `serial::load_serial_config(config_dir / "serial.yaml")`，将结果传给 `Serial` 构造函数。文件打不开时抛出 `std::runtime_error`，消息为 `SERIAL_CONFIG_OPEN_FAILED:<路径>`。文件中省略的字段保留 `SerialConfig` 默认值。加载器用 OpenCV `FileStorage` 读 YAML（跟 camera/adapter/controller 同一做法）。[配置模板](config/serial.yaml)

## CRC

```cpp
namespace serial {

// CRC8：多项式 0x31（反射 0x8C），初值 0xFF。校帧头前 4 字节（SOF + data_length + seq）。
uint8_t crc8(const uint8_t* data, std::size_t len);

// CRC16：多项式 0x1021（反射 0x8408），初值 0xFFFF。校 SOF 起至 data 末尾，小端存放。
uint16_t crc16(const uint8_t* data, std::size_t len);

}  // namespace serial
```

测试向量（协议附录）：

| 输入 | CRC8 | CRC16 |
| --- | --- | --- |
| `""`（空） | 0xFF | 0xFFFF |
| `"123456789"` | 0x0B | 0x6F91 |
| §4.1 算例帧头 `A5 0C 00 00` | 0x78 | — |
| §4.1 算例帧（SOF 至 data 末尾，19 字节） | — | 0xB827 |

## 编解码

`codec.hpp` / `codec.cpp` 按 §4 的消息表编解码和解析帧。发送编码覆盖 0x0001–0x0003，按小端打包帧头（SOF、data_length、seq、CRC8）+ cmd_id + data + CRC16。解析器收齐 5 字节帧头后先检查长度上限和 CRC8，通过后才等待剩余字节，再检查 CRC16。CRC 错误和长度越界时重新搜索 SOF。通过 CRC 的未知 cmd_id 按 data_length 跳过。解析器原样交付 seq（包括 255→0），去重和入站 ACK 匹配在 `Serial::poll()` 处理。纯解码把 0x0011、0x0013、0x0014 转为应用消息。

编解码是内部模块，app 不直接调；头文件在 include/，供笔记本测试直接调。

## 与其他类型的对应

- `VelocityCommand` ↔ `controller::Command`：vx = velocity.x，vy = velocity.y，omega = angular_velocity；字段映射由 app 完成，实际发送值受模式和位置量测时效约束。
- `VelocityCommand` ↔ 控制侧 `velocity_cmd_t`：字段名/顺序/含义 1:1。
- `VelocityFeedback` ↔ `display::Velocity` / `controller::CurrentState` 的车速：vx、vy、omega，单位已换算（m/s、rad/s），app 直接传。
- `Ack` ↔ 控制侧 `ack_t`。
- `Action` / `Mode` / `Event` 的取值与协议 §4 的表 1:1（控制侧用同名枚举）。

## 依赖

- MaixCDK（UART、pinmap），只在 serial.cpp。
- OpenCV，只在 `config_loader.cpp`（`FileStorage` 读 YAML），私有链接；公共头文件只用 C++17 标准库。
- 不依赖 pipeline/adapter/controller/display 的类型（serial 自己定义消息类型，app 做换算）。

## 构建

串口库有独立的 `CMakeLists.txt`，已接入[视觉总构建](../CMakeLists.txt)。板端视觉 App 由部署工程编译串口库源码。

部署时用 MaixCDK 交叉编译（`maixcdk build`）生成 RISC-V 可执行文件。UART 和 pinmap 的 SDK 依赖封装在 `serial.cpp` 中。

笔记本上的 `serial_tests` 包含 CRC、编解码、解析器、配置加载、并发和动作测试。并发和动作测试用模拟 UART 和引脚接口编译 `serial.cpp`。[测试说明与运行命令](tests/README.md)

板端联调计划使用 `serial_link_test`。[联调说明](tools/README.md)

## 状态

- 初版接口于 2026-11-29 确定，公开方法支持跨线程调用。[测试报告](docs/test-report.md) · [板端审核报告](docs/serial-review.md) · [动作取消报告](docs/action-cancel-report.md)
- 协议 v0.5。[协议正文](../../protocol/Serial-Communication-Protocol-v0.5.md)
