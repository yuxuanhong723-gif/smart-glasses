#include "buzzer.hpp"

#include "driver/ledc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {
constexpr ledc_mode_t kMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t kTimer = LEDC_TIMER_0;
constexpr ledc_channel_t kChannel = LEDC_CHANNEL_0;
constexpr uint32_t kDuty = 512;  // 10-bit PWM 的约 50% 占空比

void tone(uint32_t frequency_hz, uint32_t duration_ms) {
    ledc_set_freq(kMode, kTimer, frequency_hz);
    ledc_set_duty(kMode, kChannel, kDuty);
    ledc_update_duty(kMode, kChannel);
    vTaskDelay(pdMS_TO_TICKS(duration_ms));
    ledc_set_duty(kMode, kChannel, 0);
    ledc_update_duty(kMode, kChannel);
}
}  // namespace

void buzzer_init(int gpio_num) {
    ledc_timer_config_t timer_config = {};
    timer_config.speed_mode = kMode;
    timer_config.timer_num = kTimer;
    timer_config.duty_resolution = LEDC_TIMER_10_BIT;
    timer_config.freq_hz = 2000;
    timer_config.clk_cfg = LEDC_AUTO_CLK;
    ledc_timer_config(&timer_config);

    ledc_channel_config_t channel_config = {};
    channel_config.gpio_num = gpio_num;
    channel_config.speed_mode = kMode;
    channel_config.channel = kChannel;
    channel_config.intr_type = LEDC_INTR_DISABLE;
    channel_config.timer_sel = kTimer;
    channel_config.duty = 0;
    channel_config.hpoint = 0;
    ledc_channel_config(&channel_config);
}

void buzzer_alert(RiskLevel risk) {
    // 高危：三次快速高音；中危：两次；低危：一次短音。
    switch (risk) {
        case RiskLevel::High:
            tone(2600, 90); vTaskDelay(pdMS_TO_TICKS(70));
            tone(2600, 90); vTaskDelay(pdMS_TO_TICKS(70));
            tone(2600, 90);
            break;
        case RiskLevel::Medium:
            tone(2000, 140); vTaskDelay(pdMS_TO_TICKS(150));
            tone(2000, 140);
            break;
        case RiskLevel::Low:
            tone(1500, 180);
            break;
        case RiskLevel::None:
            break;
    }
}
