// ─────────────────────────────────────────────────────────────
// alert_hardware_dispatcher.cpp — 队列化提示硬件调度器实现
//
// 所属模块：AlertOutput 硬件输出端（语音 + 蜂鸣器）
// 实现要点：
//   - init()：初始化语音/蜂鸣设备（非致命，可降级）+ 创建队列
//   - emit()：非阻塞入队；队列满时驱逐最低优先级事件
//   - process_one()：阻塞消费队列，按通道位掩码分发语音/蜂鸣
//   - 统计计数：queued_（入队）/ dropped_（丢弃+驱逐）/ processed_（已处理）
//
// 通过 VoiceDevice / BuzzerDevice 接口解耦具体硬件。
// ─────────────────────────────────────────────────────────────

#include "alert_hardware_dispatcher.hpp"

#include <cstring>

#include "esp_log.h"

static const char *TAG = "alert_hw";

namespace smart_glasses {

/// 构造函数：注入语音与蜂鸣设备（硬件通过接口解耦）。
AlertHardwareDispatcher::AlertHardwareDispatcher(
    VoiceDevice &voice, BuzzerDevice &buzzer)
    : voice_(voice), buzzer_(buzzer) {}

/// 析构函数：删除 FreeRTOS 队列。
AlertHardwareDispatcher::~AlertHardwareDispatcher()
{
    if (queue_ != nullptr) {
        vQueueDelete(queue_);
        queue_ = nullptr;
    }
}

/// 初始化硬件设备与 FreeRTOS 队列。
///
/// 语音/蜂鸣设备初始化失败不阻塞系统（降级运行，
/// audio_unverified=true）；队列创建失败才视为致命。
///
/// @return true 表示初始化成功；false 表示队列创建失败
bool AlertHardwareDispatcher::init()
{
    // 初始化硬件设备（非致命）
    voice_ok_ = voice_.init();
    if (!voice_ok_) {
        ESP_LOGW(TAG, "Voice device init failed — audio_unverified");
    }

    buzzer_ok_ = buzzer_.init();
    if (!buzzer_ok_) {
        ESP_LOGW(TAG, "Buzzer device init failed — audio_unverified");
    }

    // 创建 FreeRTOS 队列（存 AlertEvent 副本，深拷贝传递）
    queue_ = xQueueCreate(kQueueDepth, sizeof(AlertEvent));
    if (queue_ == nullptr) {
        ESP_LOGE(TAG, "Failed to create alert queue");
        return false;
    }

    ESP_LOGI(TAG, "Alert hardware dispatcher ready (voice=%s, buzzer=%s)",
             voice_ok_ ? "ok" : "unverified",
             buzzer_ok_ ? "ok" : "unverified");
    return true;
}

/// AlertOutput 接口：非阻塞入队一个提示事件。
///
/// 队列未满直接入队；队列满时尝试驱逐队列中优先级最低的事件
/// 以腾出位置；若新事件优先级不高于队内最低，则丢弃新事件。
/// 全程使用超时 0，保证不阻塞调用方。
void AlertHardwareDispatcher::emit(const AlertEvent &event)
{
    if (queue_ == nullptr) {
        ++dropped_;
        return;
    }

    // 尝试入队（非阻塞）
    if (xQueueSend(queue_, &event, 0) == pdTRUE) {
        ++queued_;
        return;
    }

    // 队列满 — 驱逐最低优先级
    // 先偷窥队列中所有事件，找到优先级最低的
    AlertEvent peek_buf[kQueueDepth];
    UBaseType_t count = uxQueueMessagesWaiting(queue_);
    if (count == 0) {
        ++dropped_;
        return;
    }

    // 读取所有事件以找最低优先级
    uint8_t min_prio = 255;
    size_t min_idx = 0;
    for (UBaseType_t i = 0; i < count && i < kQueueDepth; ++i) {
        if (xQueueReceive(queue_, &peek_buf[i], 0) != pdTRUE) break;
        uint8_t p = static_cast<uint8_t>(peek_buf[i].priority);
        if (p < min_prio) { min_prio = p; min_idx = static_cast<size_t>(i); }
    }

    if (static_cast<uint8_t>(event.priority) <= min_prio) {
        // 新事件优先级不高于最低 → 丢弃新事件，恢复队列
        for (UBaseType_t i = 0; i < count && i < kQueueDepth; ++i) {
            if (i != min_idx) xQueueSend(queue_, &peek_buf[i], 0);
        }
        ++dropped_;
        return;
    }

    // 替换最低优先级：重新入队所有事件，但跳过 min_idx，换为新事件
    for (UBaseType_t i = 0; i < count && i < kQueueDepth; ++i) {
        if (i != min_idx) xQueueSend(queue_, &peek_buf[i], 0);
    }
    xQueueSend(queue_, &event, 0);
    ++queued_;
    ++dropped_;  // 计入驱逐
}

/// 从队列消费一个事件并驱动硬件。
///
/// 阻塞等待队列（portMAX_DELAY），取到事件后按通道位掩码
/// 分发到语音设备与蜂鸣设备。应在专用 FreeRTOS 任务中
/// 循环调用，形成异步消费者。
///
/// @return true 表示成功处理了一个事件；false 表示队列为空
bool AlertHardwareDispatcher::process_one()
{
    if (queue_ == nullptr) return false;

    // 阻塞等待事件（无事件时本任务挂起，不占 CPU）
    AlertEvent ev{};
    if (xQueueReceive(queue_, &ev, portMAX_DELAY) != pdTRUE) {
        return false;
    }

    // 语音：通道含 kVoice 且设备就绪才播报
    if (static_cast<uint8_t>(ev.channel) &
        static_cast<uint8_t>(AlertChannel::kVoice)) {
        if (voice_ok_ && voice_.is_ready()) {
            voice_.speak_prompt(ev.voice_prompt, ev.message);
        }
    }

    // 蜂鸣：通道含 kBuzzer、设备就绪且次数 > 0 才触发
    if (static_cast<uint8_t>(ev.channel) &
        static_cast<uint8_t>(AlertChannel::kBuzzer)) {
        if (buzzer_ok_ && buzzer_.is_ready() && ev.buzzer_beeps > 0) {
            buzzer_.beep(ev.buzzer_beeps);
        }
    }

    ++processed_;
    return true;
}

/// 查询音频硬件是否处于「未验证」降级状态。
/// 语音设备初始化失败或未就绪即为降级。
bool AlertHardwareDispatcher::audio_unverified() const
{
    return !voice_ok_ || !voice_.is_ready();
}

/// 查询队列中待处理事件数量（状态页展示用）。
uint32_t AlertHardwareDispatcher::queue_current() const
{
    if (queue_ == nullptr) return 0;
    return static_cast<uint32_t>(uxQueueMessagesWaiting(queue_));
}

/// 清零统计计数并清空队列（状态页重置用）。
void AlertHardwareDispatcher::reset_stats()
{
    queued_ = dropped_ = processed_ = 0;
    // 清空队列
    if (queue_ != nullptr) {
        xQueueReset(queue_);
    }
}

}  // namespace smart_glasses
