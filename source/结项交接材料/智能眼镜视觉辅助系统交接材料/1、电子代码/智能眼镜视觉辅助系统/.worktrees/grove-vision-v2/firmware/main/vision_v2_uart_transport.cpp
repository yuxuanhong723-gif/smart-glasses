// ─────────────────────────────────────────────────────────────
// vision_v2_uart_transport.cpp — V2 UART 传输层（实现）
//
// 所属模块：V2 数据链路驱动器 — 传输层
// 职责：实现 VisionV2UartTransport 的 UART 初始化、V2 探测握手、
//       INVOKE 命令下发，以及 SSCMA JSON 事件帧的逐帧解析。
//
// 关键点：
//   - 使用 UART_NUM_0（V2 的 XIAO 兼容排针接线对应 ESP32-S3 UART0）
//   - begin() 内含 V2 启动等待（5.5s）与 "AT+ID?" 探测握手（最多 3 次）
//   - read_json_frame() 用花括号深度配平法从字节流中切出完整 JSON 帧
// ─────────────────────────────────────────────────────────────

#include "vision_v2_uart_transport.hpp"

#include <cstring>

#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace smart_glasses {
namespace {

// Grove V2's XIAO-compatible header is wired for the ESP32-S3's UART0.
// V2 的 XIAO 兼容排针被接在 ESP32-S3 的 UART0 上。
static constexpr uart_port_t kUartPort = UART_NUM_0;  // 使用 UART0 外设
static constexpr uint32_t kStartupReadyDelayMs = 5500;  // 等待 V2 启动并进入 AT 就绪
static constexpr int kProbeAttempts = 3;                // "AT+ID?" 探测最多尝试次数
static const char *TAG = "v2_uart";                     // ESP_LOG 标签

/// 判断一帧是否为携带推理结果的 INVOKE 事件。
/// type 字段须为 1（兼容 "type": 1 与 "type":1 两种写法），
/// 且文本中包含 "INVOKE"，用于区分 type=0 的命令响应帧。
bool is_invoke_event(const char *frame)
{
    const bool event_type = std::strstr(frame, "\"type\": 1") != nullptr ||
                            std::strstr(frame, "\"type\":1") != nullptr;
    return event_type && std::strstr(frame, "INVOKE") != nullptr;
}

}  // namespace

/// 构造：仅保存引脚与波特率，不触碰硬件（真正的初始化在 begin()）。
VisionV2UartTransport::VisionV2UartTransport(int tx_pin, int rx_pin, int baud_rate)
    : tx_pin_(tx_pin), rx_pin_(rx_pin), baud_rate_(baud_rate)
{
}

/// 析构：若 UART 已初始化，删除驱动以释放端口资源。
VisionV2UartTransport::~VisionV2UartTransport()
{
    if (initialized_) {
        uart_driver_delete(kUartPort);
    }
}

/// 初始化 UART 并探测 V2 就绪状态（本类最重的一步，含两次握手等待）。
bool VisionV2UartTransport::begin()
{
    // ── 配置并安装 UART 驱动 ────────────────────────────
    // 8N1、无流控、默认时钟源——这是 V2 出厂固件期望的串口参数。
    const uart_config_t config = {
        .baud_rate = baud_rate_,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .rx_flow_ctrl_thresh = 0,
        .source_clk = UART_SCLK_DEFAULT,
        .flags = {},
    };
    // 任一环节失败（参数配置/引脚映射/驱动安装）都视为 UART 不可用
    if (uart_param_config(kUartPort, &config) != ESP_OK ||
        uart_set_pin(kUartPort, tx_pin_, rx_pin_, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK ||
        uart_driver_install(kUartPort, kRxBufferSize, 0, 0, nullptr, 0) != ESP_OK) {
        ESP_LOGE(TAG, "UART setup failed (TX=GPIO%d RX=GPIO%d)", tx_pin_, rx_pin_);
        return false;
    }

    uart_flush_input(kUartPort);
    rx_size_ = 0;
    initialized_ = true;
    // V2 emits boot diagnostics before its AT handler is ready.  A command
    // sent during that interval is parsed as an unknown command.
    // V2 上电后先输出启动诊断信息，此时 AT 处理器尚未就绪；
    // 若此刻发送命令会被当作未知命令解析，故需先等待其就绪。
    vTaskDelay(pdMS_TO_TICKS(kStartupReadyDelayMs));
    bool ready = false;
    char response[256]{};
    // ── "AT+ID?" 探测握手：确认 V2 型号与波特率匹配 ────
    for (int attempt = 0; attempt < kProbeAttempts && !ready; ++attempt) {
        uart_flush_input(kUartPort);
        // SSCMA's Arduino reference client terminates every UART command with CRLF.
        // SSCMA Arduino 参考客户端规定每条 UART 命令都以 CRLF 结尾。
        if (!write_command("AT+ID?\r\n")) {
            break;
        }
        // 单次尝试最多等 1200ms 的命令响应
        const TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(1200);
        while (xTaskGetTickCount() < deadline) {
            const TickType_t remaining = deadline - xTaskGetTickCount();
            const int length = read_json_frame(response, sizeof(response),
                                               remaining * portTICK_PERIOD_MS);
            if (length <= 0) break;
            // 期望的 ID 应答：JSON 中含 type/name/code 且 name 含 "ID?"、code 为 0
            if (std::strstr(response, "\"type\"") != nullptr &&
                std::strstr(response, "\"name\"") != nullptr &&
                std::strstr(response, "ID?") != nullptr &&
                std::strstr(response, "\"code\"") != nullptr &&
                std::strstr(response, " 0") != nullptr) {
                ready = true;
                break;
            }
            ESP_LOGW(TAG, "UART setup frame (attempt %d): %s", attempt + 1, response);
        }
        // 本轮未就绪，稍作停顿后重试
        if (!ready) vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (!ready) {
        // 探测失败：多半是接线错误或波特率不匹配，回滚驱动并返回失败
        ESP_LOGW(TAG, "V2 UART probe did not receive ID response at %d bps", baud_rate_);
        uart_driver_delete(kUartPort);
        initialized_ = false;
        return false;
    }

    ESP_LOGI(TAG, "V2 UART ready (TX=GPIO%d RX=GPIO%d @ %d)", tx_pin_, rx_pin_, baud_rate_);
    return true;
}

/// 写一条 AT 命令到 UART。返回是否把整条命令都写入成功。
bool VisionV2UartTransport::write_command(const char *command)
{
    const int expected = static_cast<int>(std::strlen(command));
    return uart_write_bytes(kUartPort, command, expected) == expected;
}

/// 下发 "AT+INVOKE=1,0,1\r\n" 触发一次 V2 推理。
/// @return true 命令已发出；false 未初始化或写入失败
bool VisionV2UartTransport::request_invoke()
{
    if (!initialized_) return false;
    return write_command("AT+INVOKE=1,0,1\r\n");
}

/// 读取一帧 INVOKE 推理事件。
/// 底层 read_json_frame() 会返回任意完整的 JSON 帧（含命令响应帧），
/// 这里循环消费，直到拿到 type=1 的推理事件或超时为止。
int VisionV2UartTransport::read_event(char *buffer, size_t capacity, uint32_t timeout_ms)
{
    if (!initialized_ || buffer == nullptr || capacity < 2) return -1;

    const TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
    while (xTaskGetTickCount() < deadline) {
        const TickType_t remaining = deadline - xTaskGetTickCount();
        const int length = read_json_frame(buffer, capacity,
                                           remaining * portTICK_PERIOD_MS);
        if (length <= 0) return -1;
        if (is_invoke_event(buffer)) return length;
    }
    return -1;
}

/// 从内部接收缓冲解析出一帧完整 JSON。
/// 扫描 rx_buffer_ 中每一个 '{' 作为帧起点，向后统计花括号深度，
/// 深度归零即找到一个完整帧；取出该帧后把剩余字节前移保留。
/// 若缓冲中尚无完整帧，则继续读 UART 追加数据；直到超时或缓冲满。
int VisionV2UartTransport::read_json_frame(char *buffer, size_t capacity, uint32_t timeout_ms)
{
    const TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
    while (xTaskGetTickCount() < deadline) {
        // ── 在现有缓冲中寻找一帧完整 JSON ───────────────
        for (size_t start = 0; start < rx_size_; ++start) {
            if (rx_buffer_[start] != '{') continue;  // 帧必须以 '{' 开始
            int depth = 0;
            for (size_t end = start; end < rx_size_; ++end) {
                if (rx_buffer_[end] == '{') ++depth;
                if (rx_buffer_[end] == '}') --depth;
                if (depth != 0) continue;  // 括号未配平，继续往后找
                // 深度归零 → 找到完整帧
                const size_t length = end - start + 1;
                if (length >= capacity) {
                    rx_size_ = 0;  // 帧超长，直接丢弃整段缓冲
                    return -1;
                }
                std::memcpy(buffer, rx_buffer_ + start, length);
                buffer[length] = '\0';
                // 把本帧之后剩余的字节前移到缓冲头部，留待下次拼接
                const size_t remaining = rx_size_ - end - 1;
                std::memmove(rx_buffer_, rx_buffer_ + end + 1, remaining);
                rx_size_ = remaining;
                return static_cast<int>(length);
            }
        }

        // ── 缓冲中没有完整帧：补充读取 ───────────────────
        if (rx_size_ == kRxBufferSize) {
            rx_size_ = 0;  // 缓冲被半帧数据填满（帧体异常），丢弃
            return -1;
        }
        const int received = uart_read_bytes(kUartPort,
            reinterpret_cast<uint8_t *>(rx_buffer_ + rx_size_),
            kRxBufferSize - rx_size_, pdMS_TO_TICKS(20));
        if (received > 0) rx_size_ += static_cast<size_t>(received);
    }
    return -1;  // 超时仍未凑齐一帧
}

}  // namespace smart_glasses
