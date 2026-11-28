// ─────────────────────────────────────────────────────────────
// buzzer_output.cpp — 有源蜂鸣器输出实现
//
// 所属模块：alert_hardware_dispatcher 硬件输出（蜂鸣器）
// 实现要点：
//   - init()：受 CONFIG_AUDIO_HARDWARE_VERIFIED 门控，硬件
//     未验证时直接禁用（audio_unverified 降级）
//   - beep(N)：异步 — 创建独立 FreeRTOS 任务执行响/静时序，
//     调用方立即返回，不阻塞视觉轮询/HTTP 任务
//   - beep_task：120ms 响 + 100ms 静音为一个周期，循环 N 次
//
// 硬件约束：GPIO → MOSFET/三极管 → 蜂鸣器 → VCC，
// 禁止 GPIO 直接驱动蜂鸣器负载。
// ─────────────────────────────────────────────────────────────

#include "buzzer_output.hpp"

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "buzzer";

// ── Kconfig 默认值 ────────────────────────────────────

#ifndef CONFIG_BUZZER_GPIO
#define CONFIG_BUZZER_GPIO 1  // D0
#endif

#ifndef CONFIG_AUDIO_HARDWARE_VERIFIED
#define CONFIG_AUDIO_HARDWARE_VERIFIED 0
#endif

namespace smart_glasses {

/// 蜂鸣任务参数。
/// 经堆分配后传给 beep_task，任务内使用完即释放。
struct BeepTaskParam {
    int gpio;
    uint8_t count;
};

/// 构造函数：使用默认值（gpio_ = -1, ready_ = false）。
BuzzerOutput::BuzzerOutput() = default;

/// 析构函数：若已占用 GPIO 则复位，并标记未就绪。
BuzzerOutput::~BuzzerOutput()
{
    if (gpio_ >= 0) {
        gpio_reset_pin(static_cast<gpio_num_t>(gpio_));
        gpio_ = -1;
    }
    ready_ = false;
}

/// 初始化蜂鸣器 GPIO。
///
/// 硬件未验证（CONFIG_AUDIO_HARDWARE_VERIFIED=0）时仅记录
/// 警告并禁用输出；验证通过后才配置输出 GPIO。
///
/// @return true 表示 GPIO 就绪可蜂鸣；false 表示降级（audio_unverified）
bool BuzzerOutput::init()
{
    if (!CONFIG_AUDIO_HARDWARE_VERIFIED) {
        ESP_LOGW(TAG, "Buzzer hardware NOT verified — "
                 "buzzer output disabled (audio_unverified)");
        ESP_LOGW(TAG, "候选引脚: GPIO%d (需经 MOSFET/三极管驱动，"
                 "禁止 GPIO 直驱蜂鸣器)", CONFIG_BUZZER_GPIO);
        ready_ = false;
        return false;
    }

    const gpio_num_t gpio = static_cast<gpio_num_t>(CONFIG_BUZZER_GPIO);

    // 配置为推挽输出、无上下拉、无中断
    gpio_config_t io_conf = {};
    io_conf.pin_bit_mask = (1ULL << gpio);
    io_conf.mode = GPIO_MODE_OUTPUT;
    io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
    io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_conf.intr_type = GPIO_INTR_DISABLE;

    esp_err_t err = gpio_config(&io_conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GPIO config failed: %s", esp_err_to_name(err));
        ready_ = false;
        return false;
    }

    // 初始化为低电平（蜂鸣器关闭）
    gpio_set_level(gpio, 0);

    gpio_ = static_cast<int>(gpio);
    ready_ = true;

    ESP_LOGI(TAG, "Buzzer ready — GPIO%d (MOSFET-driven active buzzer)", gpio);
    return true;
}

/// 非阻塞触发 N 次蜂鸣（BuzzerDevice 接口）。
///
/// 创建独立任务执行蜂鸣时序后立即返回，避免阻塞调用方
/// （如视觉轮询/HTTP 任务）。
///
/// @param count 蜂鸣周期数（每个周期 120ms 响 + 100ms 静音）
void BuzzerOutput::beep(uint8_t count)
{
    if (!ready_ || gpio_ < 0 || count == 0) return;

    // 启动独立任务执行蜂鸣时序，避免阻塞调用方
    auto *param = new BeepTaskParam{gpio_, count};
    xTaskCreate(beep_task, "buzzer_beep", 2048, param, 1, nullptr);
}

/// 查询蜂鸣器是否就绪（BuzzerDevice 接口）。
bool BuzzerOutput::is_ready() const
{
    return ready_;
}

/// 蜂鸣时序任务（FreeRTOS 任务入口）。
///
/// 从 BeepTaskParam 取出 GPIO 与次数后立即释放参数内存；
/// 循环 count 次执行「120ms 响 + 100ms 静音」，结束后自杀删除任务。
void BuzzerOutput::beep_task(void *arg)
{
    // 取出参数后立即释放堆内存（参数所有权转移给本任务）
    auto *param = static_cast<BeepTaskParam *>(arg);
    const int gpio = param->gpio;
    const uint8_t count = param->count;
    delete param;

    // 有源蜂鸣器：电平即开关，通过响/静交替时长控制听觉节律
    for (uint8_t i = 0; i < count; ++i) {
        // 120ms 响
        gpio_set_level(static_cast<gpio_num_t>(gpio), 1);
        vTaskDelay(pdMS_TO_TICKS(120));
        // 100ms 静音
        gpio_set_level(static_cast<gpio_num_t>(gpio), 0);
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    // 任务结束前自杀，释放任务栈
    vTaskDelete(nullptr);
}

}  // namespace smart_glasses
