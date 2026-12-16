# SpeedSender 多线程笔记

## 线程模型

本组件包含两个线程：

- 主线程：执行感知与控制循环，每帧调用 `set_velocity` 写入最新速度。
- 发送线程：独立循环，每 33 ms 读取共享速度并发送一帧。

拆分的原因：主循环帧率不稳定，单帧耗时可达数十毫秒；C 板超过 100 ms 未收到速度帧将清零。发送独立成线程后，发送节奏与主循环耗时解耦。

两线程共享两份状态，保护方式不同：

- 速度 `velocity_`：三个 `double`（vx、vy、omega），用 `std::mutex` 保护。
- 运行标志 `running_`：单个 `bool`，用 `std::atomic<bool>` 保护。

## 线程的创建与回收

`thread_ = std::thread(&SpeedSender::run, this);` 创建新线程，执行成员函数 `run`。成员函数隐含 `this` 参数，故须传入对象指针。`std::thread` 构造完成时线程已开始运行，无单独的启动调用。

回收规则：线程必须被 join（等待其结束）或 detach（与 `std::thread` 对象脱钩、独立运行至结束）。未回收的 `std::thread` 对象被销毁时调用 `std::terminate`，进程终止。本组件只使用 join：发送线程访问对象成员，detach 后对象销毁将导致悬空访问。

`stop()` 的顺序：先 `running_.store(false)`，再 `thread_.join()` 阻塞等待。发送线程可能正处于 `sleep_until`，唤醒后检查标志为 false 即退出循环，故 join 的等待上限为一个周期（33 ms）。

`joinable()` 表示 `thread_` 仍关联未回收的线程。重复 `stop()` 时线程已回收，`joinable()` 为 false，跳过 join，幂等成立。`stop()` 后再 `start()` 可向 `thread_` 赋新线程，前提是旧线程已回收；向仍 joinable 的 `std::thread` 赋值同样调用 terminate。

析构函数调用 `stop()`，保证调用方未手动停止时线程也被回收，代价是析构最多阻塞一个周期。

## 共享状态的保护

### 数据竞争

两线程并发访问同一内存、至少一方为写、且无同步措施，构成数据竞争，属未定义行为。`velocity_` 的读写正属此情形：无保护时发送线程可能读到新 vx 与旧 vy 的组合（撕裂读），发出从未被设置过的速度。

### mutex 与 lock_guard

`std::mutex` 保证同一时刻至多一个线程持有锁。`std::lock_guard<std::mutex>` 在构造时上锁、析构时解锁，即 RAII：离开作用域（含异常退出）自动解锁，不存在漏解锁。

`run()` 中先在锁内将 `velocity_` 拷贝到局部变量，解锁后再发送：

```cpp
serial::VelocityCommand velocity{};
{
    std::lock_guard<std::mutex> lock(mutex_);
    velocity = velocity_;
}
send_(velocity);
```

锁内仅拷贝三个 `double`，持有时间极短，主线程 `set_velocity` 的等待可忽略。若在锁内发送，串口写阻塞将传导至主线程，两线程重新耦合。

### atomic 标志

`std::atomic<bool>` 的读写无数据竞争，写入对其他线程可见。普通 `bool` 跨线程一读一写即构成数据竞争，与字节数无关。

三个操作的分工：

- `exchange(true)`：原子地写入 true 并返回旧值。`start()` 据此判断是否已在运行：旧值为 true 直接返回，避免创建第二个发送线程。若改用先 `load` 再 `store`，两步之间存在竞态窗口。
- `store(false)`：`stop()` 写入停止标志。
- `load()`：`run()` 每周期读取，false 时退出循环。

选用原则：单个标志位用 atomic；多字段须整体一致读写（如速度三元组）用 mutex。

## 发送节拍

计时使用 `std::chrono::steady_clock`，单调递增，不受系统时钟调整影响。`system_clock` 为墙上时间，可跳变，不用于间隔计时。

节拍由绝对时刻驱动：维护下一发送时刻 `next`，每周期 `next += period_`，`sleep_until(next)` 睡眠至该时刻。发送耗时自动从睡眠中扣除，长期平均周期严格等于 `period_`。若用 `sleep_for(period_)`，实际周期为 `period_` 加发送耗时与调度延迟，误差单向累积。

落后处理：若 `next` 已早于当前时刻（系统卡顿或发送阻塞超过一周期），将 `next` 重置为当前时刻。不追赶补发：速度指令为状态量，补发过期帧无意义，且占用串口带宽。

首帧不等待：`next` 初始化为当前时刻，循环先发送后睡眠，`start()` 后立即发出第一帧（初始零速）。

## 异常处理

发送调用置于 `try` 块，`catch (...)` 捕获全部异常并忽略，下一周期以最新速度重试。

不立即重试的依据：发送刚失败时立即重试大概率再次失败，属忙等；速度为状态量，丢弃一帧不丢失信息，下一帧仍为最新值；C 板 100 ms 清零阈值容忍连续丢失两帧，连续丢失三帧表明链路中断，重试无法恢复。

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
- `bool try_lock();` 尝试获取，成功返回 true，已被持有立即返回 false，不阻塞。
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

周期任务用 `sleep_until` 配合累进的绝对时刻，可消除单次执行耗时带来的累积漂移；`sleep_for` 的实际周期为睡眠时长加执行耗时，误差单向累积。

### 异常与线程

异常逸出线程入口函数时调用 `std::terminate`，进程终止。线程内可能抛异常的调用须在线程函数内捕获。`catch (...)` 捕获全部异常类型。
