// ─────────────────────────────────────────────────────────────
// syn6288_voice.cpp — SYN6288 中文语音合成模块实现
//
// 所属模块：alert_hardware_dispatcher 硬件输出（SYN6288 语音）
// 实现要点：
//   - init()：受 CONFIG_AUDIO_HARDWARE_VERIFIED 门控 — 硬件
//     未验证时直接禁用语音输出（audio_unverified 降级）
//   - 已验证时初始化 UART（默认 UART1 / TX=GPIO2 / 9600 8N1）
//   - speak()：按文本字符串匹配到语义化固定提示
//   - speak_prompt()：构造 SYN6288 帧 → UART 发送 → 等待发送完成
//
// 编码约定：文本为 GB2312，帧构造逻辑见 syn6288_packet.hpp。
// ─────────────────────────────────────────────────────────────

#include "syn6288_voice.hpp"
#include "syn6288_packet.hpp"

#include <cstdio>
#include <cstring>

#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "syn6288";

// ── Kconfig 默认值（sdkconfig 中无配置时使用）────────────

#ifndef CONFIG_SYN6288_UART_PORT_NUM
#define CONFIG_SYN6288_UART_PORT_NUM 1
#endif

#ifndef CONFIG_SYN6288_TX_GPIO
#define CONFIG_SYN6288_TX_GPIO 2  // D1
#endif

#ifndef CONFIG_SYN6288_BAUD_RATE
#define CONFIG_SYN6288_BAUD_RATE 9600
#endif

#ifndef CONFIG_AUDIO_HARDWARE_VERIFIED
#define CONFIG_AUDIO_HARDWARE_VERIFIED 0
#endif

namespace smart_glasses {

/// 构造函数：使用默认值（uart_port_ = -1, ready_ = false）。
Syn6288Voice::Syn6288Voice() = default;

/// 析构函数：若已安装 UART 驱动则释放，并标记未就绪。
Syn6288Voice::~Syn6288Voice()
{
    if (uart_port_ >= 0) {
        uart_driver_delete(static_cast<uart_port_t>(uart_port_));
        uart_port_ = -1;
    }
    ready_ = false;
}

/// 初始化语音模块。
///
/// 硬件未验证（CONFIG_AUDIO_HARDWARE_VERIFIED=0）时仅记录
/// 警告并禁用输出；验证通过后才配置并安装 UART 驱动。
///
/// @return true 表示 UART 就绪可播报；false 表示降级（audio_unverified）
bool Syn6288Voice::init()
{
    // ── 到货前：UART 初始化成功，但硬件未验证 ──────────
    // TODO: 实物接线后确认 SYN6288 供电、电平、帧格式，
    // 届时将 CONFIG_AUDIO_HARDWARE_VERIFIED 设为 y 并实机测试。

    if (!CONFIG_AUDIO_HARDWARE_VERIFIED) {
        ESP_LOGW(TAG, "SYN6288 audio hardware NOT verified — "
                 "voice output disabled (audio_unverified)");
        ESP_LOGW(TAG, "候选引脚: UART%d TX=GPIO%d @ %d bps",
                 CONFIG_SYN6288_UART_PORT_NUM,
                 CONFIG_SYN6288_TX_GPIO,
                 CONFIG_SYN6288_BAUD_RATE);
        ready_ = false;
        return false;  // audio_unverified
    }

    // ── 已验证硬件：初始化 UART ─────────────────────────
    const uart_port_t port = static_cast<uart_port_t>(CONFIG_SYN6288_UART_PORT_NUM);
    const int tx_pin = CONFIG_SYN6288_TX_GPIO;
    const int baud = CONFIG_SYN6288_BAUD_RATE;

    // 单发模式（仅 TX），9600 8N1 无流控
    uart_config_t uart_cfg{};
    uart_cfg.baud_rate = baud;
    uart_cfg.data_bits = UART_DATA_8_BITS;
    uart_cfg.parity = UART_PARITY_DISABLE;
    uart_cfg.stop_bits = UART_STOP_BITS_1;
    uart_cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    uart_cfg.source_clk = UART_SCLK_DEFAULT;

    // 第一步：配置 UART 参数（波特率/数据位/停止位等）
    esp_err_t err = uart_param_config(port, &uart_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "UART param config failed: %s", esp_err_to_name(err));
        ready_ = false;
        return false;
    }

    // 第二步：绑定 TX 引脚（RX/CTS/RTS 不接线）
    err = uart_set_pin(port, tx_pin, UART_PIN_NO_CHANGE,
                       UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "UART set pin failed: %s", esp_err_to_name(err));
        ready_ = false;
        return false;
    }

    // 第三步：安装 UART 驱动（发送缓冲 256 字节，无需接收）
    err = uart_driver_install(port, 256, 0, 0, nullptr, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "UART driver install failed: %s", esp_err_to_name(err));
        ready_ = false;
        return false;
    }

    uart_port_ = static_cast<int>(port);
    ready_ = true;

    ESP_LOGI(TAG, "SYN6288 ready — UART%d TX=GPIO%d @ %d bps",
             port, tx_pin, baud);
    return true;
}

/// 播报任意文本（VoiceDevice 接口）。
///
/// 先按文本字符串匹配到语义化固定提示（AlertVoicePrompt），
/// 再转调 speak_prompt 构造 SYN6288 帧发送。
///
/// @param text GB2312/UTF-8 语音文本；无法匹配时使用 kNone 提示
void Syn6288Voice::speak(const char *text)
{
    // 文本 → 语义化提示映射（供硬件层匹配固定播报）
    AlertVoicePrompt prompt = AlertVoicePrompt::kNone;
    if (text != nullptr && std::strcmp(text, "系统已就绪") == 0) {
        prompt = AlertVoicePrompt::kReady;
    } else if (text != nullptr && std::strcmp(text, "前方发现行人") == 0) {
        prompt = AlertVoicePrompt::kPedestrianFar;
    } else if (text != nullptr && std::strcmp(text, "前方有人请注意") == 0) {
        prompt = AlertVoicePrompt::kPedestrianNear;
    } else if (text != nullptr && std::strcmp(text, "前方行人很近请注意") == 0) {
        prompt = AlertVoicePrompt::kPedestrianImmediate;
    }
    speak_prompt(prompt, text);
}

/// 播报语义化固定提示（VoiceDevice 接口）。
///
/// 构造 SYN6288 帧 → UART 发送 → 等待发送完成（最长 100ms），
/// 全程非阻塞调用方业务。
///
/// @param prompt 语义化固定提示（决定帧内文本）
/// @param text   原始文本，仅用于日志
void Syn6288Voice::speak_prompt(AlertVoicePrompt prompt, const char *text)
{
    // 未初始化/未就绪时静默忽略（不阻塞业务）
    if (!ready_ || uart_port_ < 0) return;

    // 由语义化提示构造完整 SYN6288 帧（帧头/长度/控制码/GB2312 文本/校验和）
    uint8_t packet[64]{};
    const size_t packet_length = build_voice_packet(prompt, packet, sizeof(packet));
    if (packet_length == 0) {
        ESP_LOGE(TAG, "SYN6288 unsupported prompt=%u text=%s",
                 static_cast<unsigned>(prompt), text != nullptr ? text : "<null>");
        return;
    }

    // 一次性写入整帧，再等待发送完成（避免上半帧未发完就被覆盖）
    const uart_port_t port = static_cast<uart_port_t>(uart_port_);
    const int written = uart_write_bytes(port, packet, packet_length);
    const esp_err_t drained = uart_wait_tx_done(port, pdMS_TO_TICKS(100));
    ESP_LOGI(TAG, "SYN6288 TX: prompt=%u bytes=%d/%u drain=%s",
             static_cast<unsigned>(prompt), written,
             static_cast<unsigned>(packet_length), esp_err_to_name(drained));
}

/// 查询语音模块是否就绪（VoiceDevice 接口）。
bool Syn6288Voice::is_ready() const
{
    return ready_;
}

}  // namespace smart_glasses
