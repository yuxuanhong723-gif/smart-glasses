// ─────────────────────────────────────────────────────────────
// alert_hardware_dispatcher.hpp — 队列化提示硬件调度器（AlertOutput 实现）
//
// 所属模块：AlertOutput 硬件输出端（语音 + 蜂鸣器）
// 职责：
//   - 将 AlertEvent 非阻塞入队 FreeRTOS 队列，由独立任务异步消费
//   - 队列满时驱逐最低优先级事件，保证高优先级提示不丢
//   - 通过 VoiceDevice / BuzzerDevice 接口解耦具体硬件
//
// 实现见 alert_hardware_dispatcher.cpp。
// ─────────────────────────────────────────────────────────────

#pragma once

#include <cstdint>

#include "alert_types.hpp"
#include "voice_buzzer_interface.hpp"

// FreeRTOS
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

namespace smart_glasses {

/// 队列化提示硬件调度器。
///
/// 实现 AlertOutput，将提示事件入队到 FreeRTOS 队列，
/// 由独立任务消费并驱动 VoiceDevice / BuzzerDevice。
///
/// - emit()：非阻塞，从任意任务调用（包括视觉轮询/HTTP）
/// - process_one()：阻塞等待队列，由 alert_output_task 调用
/// - 队列满时驱逐最低优先级事件
///
/// 不绑定具体硬件 — VoiceDevice 和 BuzzerDevice 由外部注入。
class AlertHardwareDispatcher : public AlertOutput {
public:
    static constexpr size_t kQueueDepth = 16;

    AlertHardwareDispatcher(VoiceDevice &voice, BuzzerDevice &buzzer);
    ~AlertHardwareDispatcher() override;

    /// 初始化队列和硬件设备。
    /// 返回 false 不阻塞系统（降级运行，audio_unverified=true）。
    bool init();

    /// AlertOutput 接口：非阻塞入队。
    void emit(const AlertEvent &event) override;

    /// 从队列消费一个事件并驱动硬件。
    /// 应在专用 FreeRTOS 任务中循环调用。
    /// 返回 true 表示有事件被处理。
    bool process_one();

    /// ── 状态查询 ─────────────────────────────────
    bool audio_unverified() const;

    uint32_t queued_count() const { return queued_; }
    uint32_t dropped_count() const { return dropped_; }
    uint32_t processed_count() const { return processed_; }
    uint32_t queue_current() const;

    void reset_stats();

private:
    VoiceDevice &voice_;
    BuzzerDevice &buzzer_;
    QueueHandle_t queue_ = nullptr;
    bool voice_ok_ = false;
    bool buzzer_ok_ = false;

    uint32_t queued_ = 0;
    uint32_t dropped_ = 0;
    uint32_t processed_ = 0;
};

}  // namespace smart_glasses
