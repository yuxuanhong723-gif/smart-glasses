// ─────────────────────────────────────────────────────────────
// syn6288_voice.hpp — SYN6288 中文语音合成模块（VoiceDevice 实现）
//
// 所属模块：alert_hardware_dispatcher 硬件输出（SYN6288 语音）
// 职责：
//   - 实现 VoiceDevice 抽象接口，通过 UART 驱动 SYN6288 芯片
//   - 引脚/波特率通过 Kconfig 配置（"Alert Hardware Configuration"）
//   - 受 CONFIG_AUDIO_HARDWARE_VERIFIED 门控：硬件未验证时降级
//
// 实现见 syn6288_voice.cpp；帧构造见 syn6288_packet.hpp。
// ─────────────────────────────────────────────────────────────

#pragma once

#include <cstdint>

#include "voice_buzzer_interface.hpp"

namespace smart_glasses {

/// SYN6288 中文语音合成模块。
///
/// 通过 UART 发送 GB2312 编码的文本合成指令。
/// 引脚通过 Kconfig 配置（菜单 "Alert Hardware Configuration"）。
///
/// 注意：SYN6288 协议（帧头、波特率、编码）以模块实物手册为准，
/// 当前实现使用默认参数（9600 8N1, GB2312），到货后需实机验证。
class Syn6288Voice : public VoiceDevice {
public:
    Syn6288Voice();
    ~Syn6288Voice() override;

    bool init() override;
    void speak(const char *text) override;
    void speak_prompt(AlertVoicePrompt prompt, const char *text) override;
    bool is_ready() const override;

private:
    int uart_port_ = -1;
    bool ready_ = false;
};

}  // namespace smart_glasses
