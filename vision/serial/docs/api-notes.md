# serial 库 API 笔记

串口库用到的 API 和语言特性，写代码时可查。遇到新的就往里加。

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

带错误信息的异常。串口构造、读写和配置文件无法打开时用它，app 接住处理。配置内容解析失败时，OpenCV 可直接抛出 `cv::Exception`。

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
payload.assign(first, last);   // 内容换成 [first, last) 这段字节
payload.insert(payload.end(), first, last);  // 末尾插入一段字节
payload.erase(first, last);    // 删掉 [first, last) 这段
payload.clear();               // 清空
payload.begin();               // 首元素的迭代器
payload.end();                 // 末尾后一个的迭代器
```

## std::find（在一个范围里找值）

在一个范围里找一个值，找到返回它的迭代器，找不到返回 `end()`。

```cpp
auto sof = std::find(buffer_.begin(), buffer_.end(), 0xA5);
if (sof == buffer_.end()) { /* 没找到 */ }
```

## std::ptrdiff_t

两个指针相减的结果的有符号整数类型，用来表示指针或迭代器之间的距离。迭代器加法要的就是这个类型。

## static_cast（显式类型转换）

C++ 的显式转换，告诉编译器“我知道要转”。`double` 转 `float`（有意变窄）、`enum class` 转底层类型（必须显式）、宽整数转 `uint8_t`（配合 `& 0xFF` 保证安全）。

## cv::FileStorage（读 yaml 配置）

OpenCV 的配置文件读写器。仓库模板使用 `%YAML:1.0` 和 `---` 文件头。打开 YAML 文件读字段，缺字段返回空节点（`empty()` 为真）。

```cpp
cv::FileStorage fs(path, cv::FileStorage::READ);  // 只读打开
if (!fs.isOpened())
    throw std::runtime_error("SERIAL_CONFIG_OPEN_FAILED:" + path.string());
if (!fs["device"].empty())
    fs["device"] >> config.device;
```

## 位运算符

`^`（异或）：相同为 0，不同为 1；两次抵消（`a ^ b ^ b = a`）。`crc ^= data[i]` 把字节拌进 crc。
`&`（与）：都是 1 才为 1；`x & 0x01` 只取最低位。`crc & 0x01` 判断最低位是不是 1。
`>>`（右移）：所有位右移一位，低位丢掉，高位补 0。`crc >> 1`。
`>>=` / `^=` / `&=`（复合赋值）：`a >>= 1` 就是 `a = a >> 1`，先算再赋值回去；光写 `a >> 1` 不改 a。
`<<`（左移）：所有位左移一位，低位补 0，`x << 8` 把 x 挪到高 8 位。
`|`（或）：只要有一个是 1 就是 1，`a | b` 把两边占的位拼起来。

## std::queue<T>（先进先出队列）

先进先出，先放进去的先出来。消息按库内的处理顺序入队，`poll()` 一次取一个。

```cpp
std::queue<Message> q;
q.push(msg);  // 队尾放进一个
q.front();    // 看队首（不取出），返回队首元素的引用
q.pop();      // 取出队首
q.empty();    // 是不是空的
```

## std::make_unique<T>（创建 unique_ptr）

创建 `unique_ptr` 的标准写法，不用手写 `new`/`delete`。

```cpp
auto p = std::make_unique<Impl>();  // 创建一个 Impl，交给 unique_ptr 管
```

## std::move（转移所有权）

把一个对象的内容转移给另一个，不拷贝。转完之后原来的对象不要再用。

```cpp
impl_->pending_frame_ = std::move(frame);  // frame 的内容搬进 pending_frame_
Message msg = std::move(q.front());        // 把队首的消息搬出来
```

## std::chrono::duration_cast（取毫秒数）

把一段时长换算成整数。`time_since_epoch()` 是从时钟起点到现在的时长，`.count()` 取它的数值。

```cpp
auto now = std::chrono::steady_clock::now();
int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
```

## maix::peripheral::uart::UART（MaixCDK 串口）

MaixCDK 的串口类。构造时传设备名和波特率就自动打开，打开失败抛 `err::Exception`。device 为空字符串时构造不打开端口也不抛错，`is_open()` 是 false。

```cpp
maix::peripheral::uart::UART uart("/dev/ttyS1", 115200);  // 8N1 是默认值
uart.write(data, len);  // 发，返回已发字节数。当前 Linux 实现也可能返回正错误码 ERR_NOT_OPEN=6、ERR_IO=14
uart.available(0);     // 查询待收字节数。负值表示错误
uart.read(buf, 256, length, 0); // length 为已到达的正字节数，上限 256
uart.is_open();         // 端口是否已打开
```

默认的 `read(buf, 256)` 即使超时为零也会短暂等待尾字节。Serial 先查待收字节，再决定是否调用 `read`。

## maix::peripheral::pinmap::set_pin_function（切引脚功能）

把一个引脚切到指定功能。返回 `err::Err`，`ERR_NONE` 是成功。

```cpp
maix::err::Err err = maix::peripheral::pinmap::set_pin_function("A18", "UART1_RX");
if (err != maix::err::ERR_NONE) { /* 失败 */ }
```

## maix::err::Err（MaixCDK 错误码）

MaixCDK 的错误码枚举，`ERR_NONE`（0）是成功。`to_str` 把错误码翻成文字。

```cpp
maix::err::Err err = /* ... */;
if (err != maix::err::ERR_NONE)
    throw std::runtime_error(maix::err::to_str(err));
```

## std::exception（.what() 取错误信息）

所有标准异常的基类。`catch` 里用 `.what()` 取错误信息。

```cpp
catch (const std::exception &e)
{
    throw std::runtime_error(std::string("uart open failed: ") + e.what());
}
```

## sizeof（取大小）

运算符，取一个类型或对象占多少字节。

```cpp
uint8_t buf[256];
uart.read(buf, static_cast<int>(sizeof(buf)));  // sizeof(buf) = 256
```

## 整数字面量（写数字的几种进制）

进制只是写法，值是一样的。`0x12`、`0b10010`、`18` 都是 18。

```cpp
18      // 十进制，不加前缀
0x12    // 十六进制，0x 开头
0b10010 // 二进制，0b 开头（C++14 起）
022     // 八进制，0 开头 = 18；小心：010 是 8 不是 10
18u     // u = 无符号，l = long，ll = long long
```
