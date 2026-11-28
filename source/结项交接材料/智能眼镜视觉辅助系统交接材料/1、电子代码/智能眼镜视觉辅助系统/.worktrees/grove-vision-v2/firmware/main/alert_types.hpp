#pragma once

// ─────────────────────────────────────────────────────────────
// alert_types.hpp — 提示输出领域类型定义
//
// 所属模块：AlertManager 提示管理器（alert_manager / alert_types）
// 职责：
//   - 定义提示优先级（AlertPriority，由 RiskLevel 映射而来）
//   - 定义语义化固定语音（AlertVoicePrompt，供硬件层匹配预录音频）
//   - 定义输出通道（AlertChannel：语音/蜂鸣位掩码）
//   - 定义提示事件（AlertEvent）与抽象输出端（AlertOutput）
//
// 本文件不耦合任何 GPIO/UART 外设，只描述「要播什么」；
// 硬件实现（SYN6288 语音 / 蜂鸣器）在 alert_hardware_dispatcher 中。
// ─────────────────────────────────────────────────────────────

#include <cstddef>
#include <cstdint>

namespace smart_glasses {

/// 提示优先级（数值越大越紧急，供 AlertManager 排序/节流参考）。
enum class AlertPriority : uint8_t {
    kLow = 0,      ///< 低（默认/信息类）
    kNormal = 1,   ///< 普通（对应 RiskLevel::kInfo）
    kHigh = 2,     ///< 高（对应 RiskLevel::kWarning）
    kCritical = 3, ///< 最高（对应 RiskLevel::kCritical）
};

/// 语义化固定语音提示枚举。
/// 硬件层可据此匹配预录音频或 TTS 模板，避免散落的字符串字面量。
enum class AlertVoicePrompt : uint8_t {
    kNone = 0,             ///< 不播放语音
    kReady,                ///< 系统就绪播报
    kPedestrianFar,        ///< 行人（远）
    kPedestrianNear,       ///< 行人（近）
    kPedestrianImmediate,  ///< 行人（很近）
    kVehicleNear,          ///< 车辆（近）
    kVehicleImmediate,     ///< 车辆（很近）
};

/// 输出通道类型。
enum class AlertChannel : uint8_t {
    kNone   = 0,
    kVoice  = 1 << 0,
    kBuzzer = 1 << 2,
    kBoth   = kVoice | kBuzzer,
};

/// 一次提示事件。
struct AlertEvent {
    AlertPriority priority;
    AlertChannel channel;          // 哪个/哪些通道输出
    AlertVoicePrompt voice_prompt; // 硬件层使用的语义化固定语音
    char message[80];              // 语音文本（SYN6288 合成用）
    uint8_t buzzer_beeps;          // 蜂鸣器 "嘀" 次数（0 = 不触发）
    uint32_t timestamp_ms;
};

/// 抽象输出端 — 不与 GPIO/UART 耦合。
class AlertOutput {
public:
    virtual ~AlertOutput() = default;

    /// 同步发送一个提示事件。调用者保证不可阻塞；
    /// 实现方应尽快返回。
    virtual void emit(const AlertEvent &event) = 0;
};

/// 用于主机测试的假输出端，记录每次 emit 的内容。
class FakeAlertOutput final : public AlertOutput {
public:
    void emit(const AlertEvent &event) override;

    /// 查询历史事件。
    size_t event_count() const { return count_; }
    const AlertEvent &last_event() const { return last_; }
    const AlertEvent &event_at(size_t i) const { return history_[i]; }

    void reset();

private:
    AlertEvent history_[64]{};
    AlertEvent last_{};
    size_t count_ = 0;
};

}  // namespace smart_glasses
