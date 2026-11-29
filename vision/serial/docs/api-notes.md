# serial 库 API 笔记

串口库用到的标准库 API，写代码时可查。遇到新的就往里加。

## std::variant（C++17）

几选一：一次只装一个值，这个值是列出的几种类型之一，并且自己记得当前是哪一种。

```cpp
using Message = std::variant<ModeChanged, EventReported, VelocityFeedback, ActionAcked, ActionFailed>;
Message m = ModeChanged{Mode::Auto};  // 装一个 ModeChanged
```

取出来用 `std::get_if<T>`（是指针，是就返回地址，不是就返回 `nullptr`），或 `std::holds_alternative<T>` + `std::get<T>`，或 `std::visit`。

```cpp
if (auto* p = std::get_if<ModeChanged>(&m)) {
    // p->mode 是新模式
}
```

## std::optional（C++17）

可能没有值的值：要么装一个 T，要么是空的。`poll()` 没消息时返回空的 `optional`。

```cpp
std::optional<Message> poll();
auto msg = serial.poll();
if (msg) {            // 有值
    Message m = *msg;  // 解包
}
```

## std::unique_ptr（pimpl）

独占所有权的智能指针，`Serial` 用它藏实现（`Impl` 里放 MaixCDK 的 UART，头文件不 include MaixCDK）。

```cpp
struct Impl;
std::unique_ptr<Impl> impl_;
// .cpp 里：impl_ = std::make_unique<Impl>(...);
```

## std::filesystem::path

文件路径。`/` 拼路径。

```cpp
SerialConfig load_serial_config(const std::filesystem::path& path);
auto cfg = load_serial_config(config_dir / "serial.yaml");
```

## std::uint8_t / std::uint16_t / std::size_t

定宽整数：`uint8_t` 是 1 字节无符号，`uint16_t` 是 2 字节无符号，`size_t` 是长度/下标用的无符号整数。线上格式是精确字节数，所以字段用定宽类型（`Ack.cmd_id` 是 `uint16_t`，`ack_seq` 是 `uint8_t`）。

## std::chrono::steady_clock

单调时钟（只增不减，不受系统时间调整影响），用来算超时。`update()` 里拿它判断 0x0002 等 ACK 是否超过 50 ms。

```cpp
auto start = std::chrono::steady_clock::now();
// ... 等 ACK ...
auto elapsed = std::chrono::steady_clock::now() - start;
if (elapsed > std::chrono::milliseconds(50)) { /* 超时，重发 */ }
```

## std::runtime_error

带错误信息的异常。库里所有错误都转它，app 接住处理。

```cpp
throw std::runtime_error("SERIAL_CONFIG_OPEN_FAILED:" + path.string());
```

## std::memcpy（打包 float/int）

把 `float` / `int16_t` 按字节拷进 `uint8_t` 数组（小端打包）。C++17 里这样做类型转换是安全的（`reinterpret_cast` 直接转指针是未定义行为）。

```cpp
float vx = 0.5f;
uint8_t buf[4];
std::memcpy(buf, &vx, sizeof(vx));  // buf 就是 vx 的 4 个字节（小端机器上）
// 反过来：float f; std::memcpy(&f, buf, sizeof(f));
```

注意：`memcpy` 拷的是本机字节序；板子（RISC-V）和笔记本（x86）都是小端，所以线上就是小端。

## std::vector<T>

变长数组：自己管内存，能增能减，知道自己有多长。`std::vector<uint8_t>` 就是一串字节，一个元素一个字节。

```cpp
std::vector<uint8_t> payload;   // 空
payload.push_back(0xA5);        // 末尾追加一个字节
payload.size();                 // 字节数
payload[0];                     // 第 1 个字节
payload.data();                 // 底层连续内存的首地址（传给 UART write/read 用）
```
