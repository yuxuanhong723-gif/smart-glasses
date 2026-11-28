// ─────────────────────────────────────────────────────────────
// voice_buzzer_interface.hpp — 语音/蜂鸣设备抽象接口
//
// 所属模块：alert_hardware_dispatcher 硬件输出
// 职责：
//   - 定义 VoiceDevice / BuzzerDevice 抽象接口，
//     使业务层与具体硬件（SYN6288、GPIO/蜂鸣器）解耦
//   - 规定非阻塞约束：所有实现必须尽快返回，不得阻塞调用方
//
// 实现：Syn6288Voice（syn6288_voice.*）、BuzzerOutput（buzzer_output.*）。
// ─────────────────────────────────────────────────────────────

#pragma once

#include <cstdint>

#include "alert_types.hpp"

namespace smart_glasses {

/// 抽象语音设备接口。
///
/// 不与具体硬件（SYN6288、GPIO）耦合。
/// 实现方负责 UART 初始化、编码和发送；
/// 调用方只关心 speak() 是否成功入队/发送。
class VoiceDevice {
public:
    virtual ~VoiceDevice() = default;

    /// 初始化硬件（UART、引脚等）。
    /// 返回 false 表示 audio_unverified — 硬件不存在或配置错误。
    virtual bool init() = 0;

    /// 非阻塞发送语音文本。
    /// 文本为 GB2312 或 UTF-8 编码的合成指令。
    /// 实现必须尽快返回，不得阻塞 > 10ms。
    virtual void speak(const char *text) = 0;

    /// 发送语义化固定提示。默认实现保留测试设备和其他语音设备的兼容性。
    virtual void speak_prompt(AlertVoicePrompt prompt, const char *text)
    {
        (void)prompt;
        speak(text);
    }

    /// 硬件是否就绪。
    virtual bool is_ready() const = 0;
};

/// 抽象蜂鸣设备接口。
///
/// 不与具体 GPIO/LEDC 耦合。
/// 实现方负责 MOSFET 驱动和 PWM 时序。
class BuzzerDevice {
public:
    virtual ~BuzzerDevice() = default;

    /// 初始化硬件（GPIO、LEDC 等）。
    virtual bool init() = 0;

    /// 非阻塞触发 N 次蜂鸣。
    /// 每次蜂鸣约 120ms 响、100ms 静音。
    /// 实现必须尽快返回，不得阻塞等待蜂鸣完成。
    virtual void beep(uint8_t count) = 0;

    /// 硬件是否就绪。
    virtual bool is_ready() const = 0;
};

}  // namespace smart_glasses
