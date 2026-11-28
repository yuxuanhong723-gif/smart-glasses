#pragma once

#include "risk_engine.hpp"

// 无源蜂鸣器通过 LEDC PWM 输出不同节奏。GPIO 在真实接线后填写。
void buzzer_init(int gpio_num);
void buzzer_alert(RiskLevel risk);
