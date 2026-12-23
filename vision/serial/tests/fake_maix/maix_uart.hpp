#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace maix::peripheral::uart
{
    // 每组测试只构造一个 Serial。并发测试在线程启动前放入接收数据，结束后核对写出的帧。
    class UART
    {
      public:
        inline static std::vector<uint8_t> input;
        inline static std::vector<std::vector<uint8_t>> writes;

        UART(const std::string &, int) {}
        bool is_open() const { return true; }
        int available(int) const { return static_cast<int>(input.size()); }

        int read(uint8_t *data, int capacity, int count, int)
        {
            const int n = std::min({capacity, count, available(0)});
            std::copy_n(input.begin(), n, data);
            input.erase(input.begin(), input.begin() + n);
            return n;
        }

        int write(const uint8_t *data, int size)
        {
            if (writing_.test_and_set())
                throw std::runtime_error("同一 UART 的写入发生重叠");
            std::this_thread::yield();
            writes.emplace_back(data, data + size);
            writing_.clear();
            return size;
        }

      private:
        std::atomic_flag writing_ = ATOMIC_FLAG_INIT;
    };
}
