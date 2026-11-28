// ─────────────────────────────────────────────────────────────
// alert_manager.cpp — 提示管理器实现
//
// 所属模块：AlertManager 提示调度
// 实现要点：
//   - dispatch: kNone 直接拒绝，其余走 dispatch_raw 完整链路
//   - dispatch_raw 三步走：节流 → 去重 → 下发（附带统计计数）
//   - build_alert: 按「类别 × 接近等级」拼接固定短句语音文本
//   - 注意：当前实现语音与蜂鸣统一走 kVoice 通道，
//     buzzer_beeps 恒为 0（占位），实际蜂鸣次数由硬件层
//     依据 voice_prompt/优先级决定
//   - check_throttle / check_dedup 实现节流与去重环
//
// 本文件还包含主机测试专用的 FakeAlertOutput 实现。
// ─────────────────────────────────────────────────────────────

#include "alert_manager.hpp"

#include <cstdio>
#include <cstring>

namespace smart_glasses {

// ── FakeAlertOutput ──────────────────────────────────────

/// 假输出端：记录最近一次与历史（最多 64 条）的 emit 内容，供测试断言。
void FakeAlertOutput::emit(const AlertEvent &event)
{
    last_ = event;
    if (count_ < 64) {
        history_[count_++] = event;
    }
}

/// 清空历史与最近记录（回到初始空状态）。
void FakeAlertOutput::reset()
{
    count_ = 0;
    last_ = AlertEvent{};
}

// ── AlertManager ─────────────────────────────────────────

AlertManager::AlertManager(AlertOutput &output,
                           const AlertManagerConfig &config)
    : output_(output), config_(config) {}

/// 入口：从 RiskEvent 生成提示并尝试下发。
/// kNone 级别（未触发风险）直接拒绝，其余交给 dispatch_raw 走完整链路。
bool AlertManager::dispatch(const RiskEvent &risk, uint32_t now_ms)
{
    if (risk.level == RiskLevel::kNone) return false;
    return dispatch_raw(build_alert(risk), now_ms);
}

/// 核心下发链路：节流 → 去重 → 输出（任一环节失败即返回 false）。
bool AlertManager::dispatch_raw(const AlertEvent &event, uint32_t now_ms)
{
    // 1. 节流：同通道在 min_interval 内不发
    if (!check_throttle(event.channel, now_ms)) {
        ++throttled_;
        return false;
    }

    // 2. 去重：相同文本在 dedup_window 内不发
    if (!check_dedup(event.message, now_ms)) {
        ++dropped_;
        return false;
    }

    // 3. 下发
    output_.emit(event);
    ++dispatched_;
    return true;
}

/// 清零全部统计计数与节流/去重状态（测试或诊断重置用）。
void AlertManager::reset_stats()
{
    dispatched_ = throttled_ = dropped_ = 0;
    last_voice_ms_ = last_buzzer_ms_ = 0;
    dedup_write_ = 0;
    for (auto &e : dedup_ring_) { e = DedupEntry{}; }
}

/// RiskLevel → AlertPriority 映射：kCritical→kCritical, kWarning→kHigh,
/// kInfo→kNormal, 其余（含 kNone）→kLow。
AlertPriority AlertManager::map_priority(RiskLevel level)
{
    switch (level) {
    case RiskLevel::kCritical: return AlertPriority::kCritical;
    case RiskLevel::kWarning:  return AlertPriority::kHigh;
    case RiskLevel::kInfo:     return AlertPriority::kNormal;
    default:                   return AlertPriority::kLow;
    }
}

/// 将 RiskEvent 展开为 AlertEvent：
/// 填充优先级、时间戳、语音 prompt 与语音文本（固定短句）。
/// 通道统一为 kVoice；buzzer_beeps 由硬件层按 voice_prompt 决定，此处恒 0。
AlertEvent AlertManager::build_alert(const RiskEvent &risk)
{
    AlertEvent event{};
    event.priority = map_priority(risk.level);
    event.timestamp_ms = risk.timestamp_ms;
    event.voice_prompt = AlertVoicePrompt::kNone;

    // 通道分配：kNear(warning) → voice+buzzer×1, kImmediate(critical) → voice+buzzer×3
    // kFar → 不进入此函数（由 RiskEngine 过滤）
    // 注：当前各分支实际效果相同（kVoice + 蜂鸣 0），保留分支结构以便后续差异化调整
    if (risk.proximity == RelativeProximity::kImmediate) {
        event.channel = AlertChannel::kVoice;
        event.buzzer_beeps = 0;
    } else if (risk.proximity == RelativeProximity::kNear) {
        event.channel = AlertChannel::kVoice;
        event.buzzer_beeps = 0;
    } else {
        // 向后兼容：使用旧的 RiskLevel 映射
        if (risk.level == RiskLevel::kWarning ||
            risk.level == RiskLevel::kCritical) {
            event.channel = AlertChannel::kVoice;
            event.buzzer_beeps = 0;
        } else {
            event.channel = AlertChannel::kVoice;
            event.buzzer_beeps = 0;
        }
    }

    // 构造语音消息 — 使用计划书指定的固定短句
    const char *cat = "目标";
    if (risk.category == 0) cat = "行人";
    else if (risk.category == 1) cat = "车辆";
    else if (risk.category == 2) cat = "障碍物";

    const char *dir = "前方";
    if (risk.direction == RiskDirection::kLeft)   dir = "左侧";
    else if (risk.direction == RiskDirection::kRight) dir = "右侧";

    if (risk.category == 0) {
        if (risk.proximity == RelativeProximity::kImmediate) {
            event.voice_prompt = AlertVoicePrompt::kPedestrianImmediate;
            std::strncpy(event.message, "前方行人很近请注意", sizeof(event.message) - 1);
        } else if (risk.proximity == RelativeProximity::kNear) {
            event.voice_prompt = AlertVoicePrompt::kPedestrianNear;
            std::strncpy(event.message, "前方有人请注意", sizeof(event.message) - 1);
        } else {
            event.voice_prompt = AlertVoicePrompt::kPedestrianFar;
            std::strncpy(event.message, "前方发现行人", sizeof(event.message) - 1);
        }
        event.message[sizeof(event.message) - 1] = '\0';
        return event;
    }

    if (risk.category == 1) {
        if (risk.proximity == RelativeProximity::kImmediate) {
            event.voice_prompt = AlertVoicePrompt::kVehicleImmediate;
        } else if (risk.proximity == RelativeProximity::kNear) {
            event.voice_prompt = AlertVoicePrompt::kVehicleNear;
        }
    }

    if (risk.proximity == RelativeProximity::kImmediate) {
        // 方向+类别+很近，请立即注意
        std::snprintf(event.message, sizeof(event.message),
                      "%s%s很近，请立即注意", dir, cat);
    } else if (risk.proximity == RelativeProximity::kNear) {
        // 方向+类别+接近，请注意
        std::snprintf(event.message, sizeof(event.message),
                      "%s%s接近，请注意", dir, cat);
    } else {
        // 向后兼容旧 RiskLevel 格式
        const char *level_str = "注意";
        if (risk.level == RiskLevel::kWarning)  level_str = "接近";
        else if (risk.level == RiskLevel::kCritical) level_str = "很近";
        std::snprintf(event.message, sizeof(event.message),
                      "%s%s%s", dir, cat, level_str);
    }

    return event;
}

/// 节流检查：按通道位掩码判断是否距上次放行已过 min_interval。
/// 通过则更新对应通道的最近时间戳并返回 true；被拦截返回 false。
bool AlertManager::check_throttle(AlertChannel channel, uint32_t now_ms)
{
    // kVoice 位被置位 → 检查语音节流
    if (static_cast<uint8_t>(channel) & static_cast<uint8_t>(AlertChannel::kVoice)) {
        if (last_voice_ms_ != 0 &&
            (now_ms - last_voice_ms_) < config_.voice_min_interval_ms) {
            return false;
        }
        last_voice_ms_ = now_ms;
    }
    // kBuzzer 位被置位 → 检查蜂鸣节流
    if (static_cast<uint8_t>(channel) & static_cast<uint8_t>(AlertChannel::kBuzzer)) {
        if (last_buzzer_ms_ != 0 &&
            (now_ms - last_buzzer_ms_) < config_.buzzer_min_interval_ms) {
            return false;
        }
        last_buzzer_ms_ = now_ms;
    }
    return true;
}

/// 去重检查：message 与去重环中 8 条历史比对，窗口内（< dedup_window_ms）
/// 重复则拒绝；否则把本条写入环并返回 true。
bool AlertManager::check_dedup(const char *message, uint32_t now_ms)
{
    for (uint8_t i = 0; i < 8; ++i) {
        if (dedup_ring_[i].message[0] == '\0') continue;  // 空槽跳过
        if (std::strcmp(dedup_ring_[i].message, message) != 0) continue;  // 文本不同跳过
        if ((now_ms - dedup_ring_[i].timestamp_ms) < config_.dedup_window_ms) {
            return false;  // 窗口内重复 → 拒绝
        }
    }
    // 写入去重环（环形覆盖最旧条目）
    std::strncpy(dedup_ring_[dedup_write_].message, message, 79);
    dedup_ring_[dedup_write_].message[79] = '\0';
    dedup_ring_[dedup_write_].timestamp_ms = now_ms;
    dedup_write_ = (dedup_write_ + 1) % 8;
    return true;
}

}  // namespace smart_glasses
