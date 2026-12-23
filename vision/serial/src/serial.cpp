// Serial 实现：pimpl，MaixCDK UART 只出现在这里
// Serial 实现：UART 收发 + 动作可靠发送

#include "serial/serial.hpp"

#include "serial/codec.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <stdexcept>
#include <string>
#include <vector>

#include "maix_err.hpp"
#include "maix_pinmap.hpp"
#include "maix_uart.hpp"

namespace serial
{
    namespace
    {
        // 全部写完才返回；写失败抛错。
        // UART::write() 头文件说失败返回负数，但 Linux 实现返回正的错误码
        // （ERR_NOT_OPEN=6、ERR_IO=14）。SDK 内部会循环写入，全部写完时返回满长。
        // 底层返回 0 时 SDK 也可能返回短写长度，这里把 6 / 14 视为错误并抛出。
        // 注意：这个判断依赖帧长不是 6 / 14 字节（目前 10 / 12 / 21，都不是）；
        // 以后加新消息时，别让帧长正好是 14 字节（即 data 别是 5 字节）。
        void write_all(maix::peripheral::uart::UART &uart, const uint8_t *data, std::size_t len)
        {
            std::size_t sent = 0;
            while (sent < len)
            {
                if (!uart.is_open())
                    throw std::runtime_error("uart write failed: not open");
                const int n = uart.write(data + sent, static_cast<int>(len - sent));
                if (n < 0 || n == static_cast<int>(maix::err::ERR_NOT_OPEN) ||
                    n == static_cast<int>(maix::err::ERR_IO) || n > static_cast<int>(len - sent))
                    throw std::runtime_error(
                        "uart write failed: " +
                        maix::err::to_str(static_cast<maix::err::Err>(n < 0 ? -n : n)));
                if (n == 0)
                    throw std::runtime_error("uart write failed: no bytes sent");
                sent += static_cast<std::size_t>(n);
            }
        }

        // 单调时钟，毫秒。重发定时器用。
        int64_t now_ms()
        {
            const auto now = std::chrono::steady_clock::now();
            return std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch())
                .count();
        }
    } // namespace

    struct Serial::Impl
    {
        SerialConfig config_; // update() 读超时和重发次数配置
        std::unique_ptr<maix::peripheral::uart::UART> uart_; // 收发
        Parser parser_; // 拼帧
        // 消息按处理顺序排队，update() 产生的 ActionFailed 等下次 poll() 交出去
        std::queue<Message> message_queue_; // 已解析的消息 + ActionAcked / ActionFailed，按入队顺序
        std::mutex mutex_; // 公开方法共用，保护 UART、解析器、消息队列、发送序号、待确认动作和去重记录
        uint8_t next_seq_ = 0;              // 下一帧的 seq，每发一帧 +1，所有发出的帧共用一个计数器（接收方按 cmd_id 分别去重）

        // 0x0002 动作的“可靠发送”状态（发出去的动作有没有被对方确认（等 ACK、超时重发、失败上报））
        // 待确认动作（可靠发送）。G3 一次只发一个动作。
        bool has_pending_action_ = false; // 开关
        Action pending_action_ = Action::Deliver; // ActionAcked/ActionFailed 里填的动作
        std::vector<uint8_t> pending_frame_; // 已编码的 0x0002 帧，重发时原样发
        uint8_t pending_seq_ = 0;            // 跟 ACK 的 ack_seq 对
        int retries_ = 0;                    // 已重发次数
        int64_t last_send_ms_ = 0;           // 上次发送（首发或重发）的时间（算超时）

        // 去重：上次收到的 0x0011 / 0x0013 的 seq 和 data 值。seq 和值都相同才算重复，只回 ACK，不再上报。
        std::optional<uint8_t> last_mode_seq_;
        std::optional<uint8_t> last_mode_value_;
        std::optional<uint8_t> last_event_seq_;
        std::optional<uint8_t> last_event_value_;
    };

    // 构造时设置引脚复用（切 A18/A19 pinmux）、打开 UART，失败抛异常
    Serial::Serial(const SerialConfig &config) : impl_(std::make_unique<Impl>())
    {
        impl_->config_ = config;
        const char *stage = "pinmap set_pin_function failed: ";
        try
        {
            const maix::err::Err err_rx =
                maix::peripheral::pinmap::set_pin_function("A18", "UART1_RX");
            if (err_rx != maix::err::ERR_NONE)
                throw std::runtime_error(std::string("A18->UART1_RX: ") +
                                         maix::err::to_str(err_rx));
            const maix::err::Err err_tx =
                maix::peripheral::pinmap::set_pin_function("A19", "UART1_TX");
            if (err_tx != maix::err::ERR_NONE)
                throw std::runtime_error(std::string("A19->UART1_TX: ") +
                                         maix::err::to_str(err_tx));

            stage = "uart open failed: ";
            impl_->uart_ =
                std::make_unique<maix::peripheral::uart::UART>(config.device, config.baudrate);
            // device 为空时 UART 构造不打开端口也不抛错，这里直接拦住，不让一个打不开的 Serial 存在。
            if (!impl_->uart_->is_open())
                throw std::runtime_error("uart not open: " + config.device);
        }
        catch (const std::exception &e)
        {
            throw std::runtime_error(std::string(stage) + e.what());
        }
    }

    Serial::~Serial() = default;

    // 发送 0x0001 帧，失败抛异常。
    void Serial::send_velocity(const VelocityCommand &command)
    {
        std::lock_guard<std::mutex> lock(impl_->mutex_);
        const std::vector<uint8_t> frame = encode_velocity(command, impl_->next_seq_++);
        write_all(*impl_->uart_, frame.data(), frame.size());
    }

    // 发送 0x0002 帧，启动可靠发送（等 ACK、超时重发、失败上报），失败抛异常。
    void Serial::send_action(Action action)
    {
        std::lock_guard<std::mutex> lock(impl_->mutex_);
        const uint8_t seq = impl_->next_seq_++;
        std::vector<uint8_t> frame = encode_action(action, seq);
        write_all(*impl_->uart_, frame.data(), frame.size());
        // 发送成功后才记为待确认。（发失败抛错，不记）
        impl_->pending_frame_ = std::move(frame); // 重发用这个
        impl_->pending_action_ = action;
        impl_->pending_seq_ = seq;
        impl_->retries_ = 0;
        impl_->has_pending_action_ = true; // 开关：区分现在有没有动作在等ACK
        impl_->last_send_ms_ = now_ms();
    }

    // 轮询：有消息就返回，没有消息就返回 std::nullopt。失败抛异常。
    std::optional<Message> Serial::poll()
    {
        std::lock_guard<std::mutex> lock(impl_->mutex_);
        // 先把队列里已到的消息按顺序交出去（update() 产生的 ActionFailed 走这里）。
        if (!impl_->message_queue_.empty())
        {
            Message msg = std::move(impl_->message_queue_.front());
            impl_->message_queue_.pop(); // 删空壳
            return msg;
        }

        // 反馈名义速率为 30 Hz。一帧最多 73 字节，一次读取最多 256 字节。
        constexpr int capacity = 256;
        uint8_t buf[capacity];
        auto &uart = *impl_->uart_;
        // 仅读取已到达的字节，跳过 SDK 默认读空后的等待。
        const int available = uart.available(0);
        const int n = available > 0 ? uart.read(buf, capacity, std::min(available, capacity), 0)
                                    : available;
        if (n < 0)
            throw std::runtime_error("uart read failed: " +
                                     maix::err::to_str(static_cast<maix::err::Err>(-n)));
        if (n > 0)
            impl_->parser_.feed(buf, static_cast<std::size_t>(n));

        // 逐帧处理，直到取到一条消息，或没有完整帧。
        while (true)
        {
            std::optional<Frame> frame = impl_->parser_.next_frame();
            if (!frame)
                return std::nullopt;

            if (frame->cmd_id == 0x0012) // 0x0012 按照待确认动作匹配
            {
                // ACK：对上待确认动作才算 ActionAcked。
                if (frame->payload.size() == 3)
                {
                    const uint16_t ack_cmd_id =
                        static_cast<uint16_t>(frame->payload[0] | (frame->payload[1] << 8)); // 小端，合成回数值
                    const uint8_t ack_seq = frame->payload[2];
                    if (impl_->has_pending_action_ && ack_cmd_id == 0x0002 &&
                        ack_seq == impl_->pending_seq_)
                    {
                        impl_->message_queue_.push(ActionAcked{impl_->pending_action_});
                        impl_->has_pending_action_ = false;
                    }
                }
                // 不是等的那条 ACK，丢掉。
            }
            else
            {
                // 0x0011 / 0x0013：先回 0x0003 ACK，再去重。
                if (frame->cmd_id == 0x0011 || frame->cmd_id == 0x0013)
                {
                    const Ack ack{frame->cmd_id, frame->seq};
                    const std::vector<uint8_t> ack_frame = encode_ack(ack, impl_->next_seq_++);
                    write_all(*impl_->uart_, ack_frame.data(), ack_frame.size());

                    if (frame->cmd_id == 0x0011)
                    {
                        if (frame->payload.size() == 1 && impl_->last_mode_seq_ &&
                            *impl_->last_mode_seq_ == frame->seq && impl_->last_mode_value_ &&
                            *impl_->last_mode_value_ == frame->payload[0])
                            continue; // 重复帧，已回 ACK，不上报
                        if (frame->payload.size() ==
                            1) // 守卫，0x0011/0x0013 的 data 只能是 1 字节，长度不对时不读 `payload[0]`、不更新去重状态，交给后面的 `decode_frame` 拒掉。
                        {
                            impl_->last_mode_seq_ = frame->seq;
                            impl_->last_mode_value_ = frame->payload[0];
                        }
                    }
                    else
                    {
                        if (frame->payload.size() == 1 && impl_->last_event_seq_ &&
                            *impl_->last_event_seq_ == frame->seq && impl_->last_event_value_ &&
                            *impl_->last_event_value_ == frame->payload[0])
                            continue; // 重复帧，已回 ACK，不上报
                        if (frame->payload.size() == 1)
                        {
                            impl_->last_event_seq_ = frame->seq;
                            impl_->last_event_value_ = frame->payload[0];
                        }
                    }
                }

                // 其余（0x0011 / 0x0013 已去重、0x0014）：翻成消息。
                std::optional<Message> msg = decode_frame(*frame);
                if (msg)
                    impl_->message_queue_.push(std::move(*msg));
            }

            // 统一交付口每次 poll() 最多返回一条消息，便于 G3 逐条处理。反馈和主循环都约 30 Hz 时，
            // 每轮只取一条恰好跟上反馈，突发事件可能让后面的 ACK 多等一轮（约 33 ms）或更久。
            // 当前应用每轮轮询至空再调 update()。G3 联调时仍需核对轮询频率和 ACK 处理延迟。
            if (!impl_->message_queue_.empty())
            {
                Message out = std::move(impl_->message_queue_.front());
                impl_->message_queue_.pop();
                return out;
            }
            // 这帧没产生消息，继续找下一帧。
        }
    }

    // 轮询：检查是否有待确认动作超时，超时就重发或上报失败。失败抛异常。
    // 超时先看重发次数，没用完就重发并刷新时间戳，用完了就推 ActionFailed 进队列，清待确认。
    void Serial::update()
    {
        std::lock_guard<std::mutex> lock(impl_->mutex_);
        if (!impl_->has_pending_action_)
            return;
        const int64_t elapsed_ms = now_ms() - impl_->last_send_ms_;
        if (elapsed_ms < impl_->config_.ack_timeout_ms)
            return;
        if (impl_->retries_ < impl_->config_.max_retries)
        {
            write_all(*impl_->uart_, impl_->pending_frame_.data(), impl_->pending_frame_.size());
            impl_->last_send_ms_ = now_ms();
            ++impl_->retries_;
            return;
        }
        impl_->message_queue_.push(ActionFailed{impl_->pending_action_});
        impl_->has_pending_action_ = false;
    }

    // poll() 匹配 ACK 和 update() 重发都先检查待确认标志。
    void Serial::cancel_pending_action()
    {
        std::lock_guard<std::mutex> lock(impl_->mutex_);
        impl_->has_pending_action_ = false;
    }
} // namespace serial
