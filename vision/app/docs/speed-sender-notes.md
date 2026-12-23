# SpeedSender 多线程笔记

## 线程模型

典型用法中，主线程负责控制，`SpeedSender` 创建一个发送线程。

- 主线程：执行感知与控制循环，每帧调用 `set_velocity` 写入最新速度。
- 发送线程：独立循环，默认每 33 ms 读取共享速度并发送一帧。周期可配，调用方保证为正。

主循环帧率不稳定，单帧耗时可达数十毫秒。C 板超过 100 ms 未收到速度帧将清零。独立发送时，即使主循环卡在取图，C 板仍会收到速度帧。正式主程序为每条命令给出截止时刻，发送线程到期后改发零速。只传速度的调用保持原行为，持续发送最后一次设置的值。

两线程共享速度和运行标志，分别使用以下同步方式。

- 速度 `velocity_` 的三个 `double`（vx、vy、omega）与截止时刻 `valid_until_` 共用一把 `std::mutex`。
- 运行标志 `running_`：单个 `bool`，用 `std::atomic<bool>` 保护。

## 线程的创建与回收

`thread_ = std::thread(&SpeedSender::run, this);` 创建新线程，执行成员函数 `run`。成员函数隐含 `this` 参数，故须传入对象指针。构造成功后无需单独启动，首次执行回调的时刻由调度决定。

`start()` 在创建线程前置位 `running_`。若首次创建失败，调用线程固定等待 50 ms，再尝试一次，不区分错误码。若第二次仍失败，先将 `running_` 恢复为 false，再抛出第二次异常。之后可以直接再次调用 `start()`。这段等待只用于创建线程，与发送周期独立。

回收规则：线程必须被 join（等待其结束）或 detach（与 `std::thread` 对象脱钩、独立运行至结束）。未回收的 `std::thread` 对象被销毁时调用 `std::terminate`，进程终止。本组件只使用 join：发送线程访问对象成员，detach 后对象销毁将导致悬空访问。

`stop()` 的顺序：先 `running_.store(false)`，再 `thread_.join()` 阻塞等待。若发送线程正在 `sleep_until`，通常需等到下一拍才检查停止标志。若已进入本轮发送，还要等回调返回。回调阻塞和线程调度都可能延长等待，无法保证一个周期内结束。

`joinable()` 表示 `thread_` 仍关联未回收的线程。重复 `stop()` 时线程已回收，`joinable()` 为 false，跳过 join，幂等成立。`stop()` 后再 `start()` 可向 `thread_` 赋新线程，前提是旧线程已回收；向仍 joinable 的 `std::thread` 赋值同样调用 terminate。

析构函数调用 `stop()`，未手动停止时也会等待线程退出。调用方须串行管理启停和析构，不能从发送回调中停止或销毁发送器，否则会尝试等待当前线程自身退出。回调引用的外部对象要保留到发送线程退出。停止不会清空速度或额外发送零速。

## 共享状态的保护

### 数据竞争

两线程并发访问同一内存、至少一方为写、且无同步措施，构成数据竞争，属未定义行为。`velocity_` 的读写正属此情形：无保护时发送线程可能读到新 vx 与旧 vy 的组合（撕裂读），发出从未被设置过的速度。

### mutex 与 lock_guard

`std::mutex` 保证同一时刻至多一个线程持有锁。`std::lock_guard<std::mutex>` 在构造时上锁、析构时解锁，即 RAII：离开作用域（含异常退出）自动解锁，不存在漏解锁。

`run()` 在锁内检查有效期并取值，解锁后再发送。

```cpp
serial::VelocityCommand velocity{};
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (std::chrono::steady_clock::now() < valid_until_)
        velocity = velocity_;
}
send_(velocity);
```

把速度和期限放在一起，避免用新期限延长旧命令。到期时局部变量保持零初值，重复发送不会延长有效期。回调在锁外执行，即使发送尚未返回，主线程仍能调用 `set_velocity`。已复制的帧保持原值，两次取值之间的多次更新只保留最后一次。若在锁内发送，串口写阻塞将传导至主线程，两线程重新耦合。

### atomic 标志

`std::atomic<bool>` 的读写无数据竞争，写入对其他线程可见。普通 `bool` 跨线程一读一写即构成数据竞争，与字节数无关。

三个操作的分工：

- `exchange(true)`：原子地写入 true 并返回旧值。`start()` 据此判断是否已在运行：旧值为 true 直接返回，避免创建第二个发送线程。该标志不保护 `thread_` 的赋值和回收，启停仍由调用方串行执行。
- `store(false)` 在 `stop()` 或第二次创建线程失败时清除运行标志。
- `load()`：`run()` 每周期读取，false 时退出循环。

选用原则：单个标志位用 atomic；多字段须整体一致读写（如速度三元组）用 mutex。

## 发送节拍

计时使用 `std::chrono::steady_clock`，单调递增，不受系统时钟调整影响。`system_clock` 为墙上时间，可跳变，不用于间隔计时。

节拍由绝对时刻驱动：维护下一发送时刻 `next`，每周期 `next += period_`，`sleep_until(next)` 睡眠至该时刻。发送耗时占用本周期预算，未超期时下一拍仍瞄准原定时刻。调度延迟和回调耗时会影响实测周期。若用 `sleep_for(period_)`，实际周期为 `period_` 加发送耗时与调度延迟，误差单向累积。

落后处理：若 `next` 已早于当前时刻（系统卡顿或发送阻塞超过一周期），将 `next` 重置为当前时刻。下一轮可立即发送最新值，后续从这个时刻重新计时。跳过的各拍不会逐一补发，避免占用串口带宽。

首帧不等待。`next` 初始化为当前时刻，循环先发送后睡眠，首帧取当时的最新值。启动前已设置或停止后重启时沿用保留的速度和期限。未设置或已过期时发零速。

## 异常处理

发送调用置于 `try` 块，`catch (...)` 捕获全部异常并忽略，下一周期以最新速度重试。

发送异常不触发额外的 50 ms 等待。速度是状态量，下一拍直接读取最新值。默认周期 33 ms，连续两次失败后，即使第三次成功，两次成功发送的理想间隔也已有 99 ms。调度和传输延迟可能使实际收帧间隔超过 100 ms。联调时须按[协议 v0.5](../../../protocol/Serial-Communication-Protocol-v0.5.md#5-规则)检查实际收帧间隔。

必须捕获的依据：异常逸出线程函数将调用 `std::terminate`。发送失败不应终止视觉进程。

## API 参考

本节为所用标准库设施的通用说明，不针对本组件。头文件与签名以 C++17 为准。

### std::thread

头文件 `<thread>`。表示一个可独立执行的线程。

- 构造：`template <class F, class... Args> explicit thread(F&& f, Args&&... args);`
  创建新线程并立即开始执行，以 `args...` 为参数调用 `f`。参数按值拷贝传入线程；传引用须用 `std::ref` 包装。成员函数指针作为 `f` 时，第一个参数须为对象指针或引用。
- `bool joinable() const noexcept;`
  返回是否关联一个尚未回收的线程。默认构造、已 join、已 detach、已被移动的 thread 对象返回 false。
- `void join();`
  阻塞当前线程，直至被关联线程执行结束。调用后 `joinable()` 为 false。对不可 join 的对象调用抛 `std::system_error`。
- `void detach();`
  使线程与对象脱钩，独立运行至结束。调用后 `joinable()` 为 false。脱钩线程访问的外部对象须保证存活至其结束。
- 析构：若析构时 `joinable()` 为 true，调用 `std::terminate`。
- 移动赋值：目标对象若仍 joinable，调用 `std::terminate`；否则接管源对象的线程。

### `std::atomic<T>`

头文件 `<atomic>`。保证对 `T` 的读写为原子操作，无数据竞争，且写入对其他线程可见（默认内存序 `memory_order_seq_cst`，顺序一致性）。

- `T load() const noexcept;` 原子读取当前值。
- `void store(T desired) noexcept;` 原子写入。
- `T exchange(T desired) noexcept;` 原子地写入新值并返回旧值，读改写为单一原子步骤。
- `bool compare_exchange_strong(T& expected, T desired) noexcept;` 当前值等于 `expected` 时写入 `desired` 并返回 true；否则将当前值写入 `expected` 并返回 false。

### std::mutex

头文件 `<mutex>`。互斥量，同一时刻至多一个线程持有。不可拷贝、不可移动。

- `void lock();` 获取锁。已被其他线程持有时阻塞等待。同一线程重复 lock 未定义行为。
- `bool try_lock();` 尝试获取，成功返回 true，已被持有立即返回 false，不阻塞。允许未被持有时偶发失败。
- `void unlock();` 释放锁。须由持有线程调用。

### `std::lock_guard<Mutex>`

头文件 `<mutex>`。RAII 锁管理器：构造时对传入 mutex 调用 `lock()`，析构时调用 `unlock()`。不可拷贝、不可移动。作用域结束（含异常退出）自动解锁。

- `explicit lock_guard(Mutex& m);` 上锁并接管。
- `lock_guard(Mutex& m, std::adopt_lock_t);` 接管已持有的锁，不重复上锁。

### std::chrono::steady_clock

头文件 `<chrono>`。单调时钟：`now()` 返回的时间点不回退，不受系统时钟调整影响。适用于间隔测量与周期调度。

- `static time_point now() noexcept;` 返回当前时间点。
- `time_point` 可与 `duration`（如 `std::chrono::milliseconds`）加减，得到新的时间点；两时间点相减得到 `duration`。

### std::this_thread::sleep_until / sleep_for

头文件 `<thread>`。使当前线程睡眠。

- `template <class Clock, class Duration> void sleep_until(const std::chrono::time_point<Clock, Duration>& abs_time);`
  睡眠至指定绝对时刻。`abs_time` 已过时立即返回。实际唤醒时刻不早于 `abs_time`，可因调度延迟而晚于。
- `template <class Rep, class Period> void sleep_for(const std::chrono::duration<Rep, Period>& rel_time);`
  睡眠指定时长。实际睡眠不短于该时长。

周期任务用 `sleep_until` 配合累进的绝对时刻，在未超期时可避免将每次执行耗时累加到后续计划时刻；`sleep_for` 的实际周期为睡眠时长加执行耗时，误差单向累积。

### 异常与线程

异常逸出线程入口函数时调用 `std::terminate`，进程终止。线程内可能抛异常的调用须在线程函数内捕获。`catch (...)` 捕获全部异常类型。
