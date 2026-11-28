// ─────────────────────────────────────────────────────────────
// vision_v2_uart_transport.hpp — V2 UART 传输层（声明）
//
// 所属模块：V2 数据链路驱动器 — 传输层
// 职责：通过 ESP32-S3 的 UART 外设与 Grove Vision AI V2 通信，
//       实现 SSCMA 命令下发与事件帧读取。这是当前实际使用的
//       实机传输后端。
//
// 实机参数：TX=GPIO43 / RX=GPIO44 @ 921600 波特率
//   （main.cpp 中 g_transport(43, 44, 921600) 传入）
// 协议：SSCMA AT 指令集，命令以 CRLF 结尾，事件为 JSON 文本帧。
// ─────────────────────────────────────────────────────────────

#pragma once

#include <cstddef>

#include "vision_v2_transport.hpp"

namespace smart_glasses {

/// Grove Vision AI V2 — UART 真实传输实现（当前主用后端）。
///
/// 职责链：begin() 初始化 UART 驱动并探测 V2（等待启动完成、
///         发送 "AT+ID?" 握手确认型号），request_invoke() 下发
///         INVOKE 命令，read_event() 逐帧解析出完整 JSON 事件。
///
/// 内部维护跨调用保留的接收缓冲，能自动跳过 SSCMA 的 type=0
/// 命令响应帧，只向上层返回 type=1 的推理事件帧。
class VisionV2UartTransport final : public VisionV2Transport {
public:
    /// @param tx_pin     TX GPIO 编号（XIAO → V2，实机为 GPIO43）
    /// @param rx_pin     RX GPIO 编号（V2 → XIAO，实机为 GPIO44）
    /// @param baud_rate  波特率（默认 921600，V2 出厂固件）
    explicit VisionV2UartTransport(int tx_pin, int rx_pin, int baud_rate = 921600);
    /// 析构 — 若已初始化，删除 UART 驱动释放端口。
    ~VisionV2UartTransport() override;

    /// 初始化 UART（参数/引脚/驱动安装）并探测 V2 是否就绪。
    /// @return true  UART 链路可用；false 初始化或探测失败（上层降级）
    bool begin() override;
    /// 下发 "AT+INVOKE=1,0,1\r\n" 触发一次推理。
    /// @return true 命令已完整写入 UART；false 未初始化或写入失败
    bool request_invoke() override;
    /// 读取一帧 INVOKE 推理事件（自动跳过 type=0 命令响应帧）。
    /// @param buffer     输出缓冲区
    /// @param capacity   缓冲区容量（字节）
    /// @param timeout_ms 读取超时（毫秒）
    /// @return 事件帧字节数；失败/超时返回 -1
    int read_event(char *buffer, size_t capacity, uint32_t timeout_ms) override;

private:
    static constexpr size_t kRxBufferSize = 2048;  // 接收缓冲大小（字节）

    /// 从内部缓冲解析出一帧完整 JSON（从 '{' 到配平的 '}'）。
    /// 缓冲不足时继续读 UART；缓冲已满仍不成帧则整体丢弃并返回 -1。
    /// @return 帧字节数（含拷贝到 buffer，末尾补 '\0'）；失败返回 -1
    int read_json_frame(char *buffer, size_t capacity, uint32_t timeout_ms);
    /// 写一条 AT 命令（含 CRLF 结尾）到 UART。
    /// @return true 字节全部写入；false 写入不完整
    bool write_command(const char *command);

    int tx_pin_;                          // TX GPIO 编号
    int rx_pin_;                          // RX GPIO 编号
    int baud_rate_;                       // 波特率
    size_t rx_size_ = 0;                  // rx_buffer_ 中当前有效字节数
    char rx_buffer_[kRxBufferSize]{};     // 接收缓冲（跨调用保留未取完的字节）
    bool initialized_ = false;            // begin() 是否已成功
};

}  // namespace smart_glasses
