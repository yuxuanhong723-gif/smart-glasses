// ─────────────────────────────────────────────────────────────
// buzzer_output.hpp — 有源蜂鸣器输出（BuzzerDevice 实现）
//
// 所属模块：alert_hardware_dispatcher 硬件输出（蜂鸣器）
// 职责：
//   - 实现 BuzzerDevice 抽象接口，通过 GPIO 电平控制蜂鸣器
//   - beep(N) 异步执行 N 个「120ms 响 + 100ms 静音」周期
//   - GPIO 控制脚通过 Kconfig 配置，默认 D0/GPIO1
//
// 实现见 buzzer_output.cpp。
// ─────────────────────────────────────────────────────────────

#pragma once

#include <cstdint>

#include "voice_buzzer_interface.hpp"

namespace smart_glasses {

/// 有源蜂鸣器输出（经 MOSFET/三极管驱动）。
///
/// 通过 LEDC PWM 控制蜂鸣器：
/// - 120ms 响 + 100ms 静音为一个周期
/// - beep(N) 表示 N 个响/静周期
/// - GPIO 控制脚通过 Kconfig 配置，默认 D0/GPIO1
///
/// 硬件设计约束：GPIO → MOSFET 栅极/三极管基极 → 蜂鸣器 → VCC，
/// 禁止 GPIO 直接驱动蜂鸣器负载。
class BuzzerOutput : public BuzzerDevice {
public:
    BuzzerOutput();
    ~BuzzerOutput() override;

    bool init() override;
    void beep(uint8_t count) override;
    bool is_ready() const override;

private:
    int gpio_ = -1;
    bool ready_ = false;
    static void beep_task(void *arg);
};

}  // namespace smart_glasses
