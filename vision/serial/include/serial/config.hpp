// 串口库配置
// SerialConfig
#pragma once

#include <string>

namespace serial
{

    struct SerialConfig
    {
        std::string device = "/dev/ttyS1"; // 串口设备路径，UART1
        int baudrate = 115200;             // 波特率，协议 §1 固定 115200 8N1
        int ack_timeout_ms = 50;           // ACK 超时，ms，协议 §5
        int max_retries = 3;               // 0x0002 最多重发次数，协议 §5
    };

} // namespace serial
