#pragma once

// ─────────────────────────────────────────────────────────────
// diagnostics.hpp — 系统级诊断快照
//
// 所属模块：跨模块可观测性（诊断层）
// 职责：定义全系统运行指标的集中式结构，供状态网页 / 诊断面板只读展示。
//
// 生产者：main.cpp 的 vision_poll_task 与 alert_output_task
//         （通过 g_diag_mutex 互斥保护后写入）
// 消费者：status_web_service（只读快照，不做任何写入）
// 约定：全部字段为整数/字符数组/布尔，可直接串行化到 JSON。
// ─────────────────────────────────────────────────────────────

#include <cstdint>

#include "risk_types.hpp"

namespace smart_glasses {

/// 系统级诊断快照 — 跨模块可观测性数据。
///
/// 由 main.cpp 中的 vision_poll_task 在每个周期更新，
/// status_web_service 以只读方式快照此结构。
struct DiagnosticsSnapshot {
    // ── V2 通信 ─────────────────────────────────
    uint32_t total_polls = 0;           // poll_once 调用总次数
    uint32_t successful_polls = 0;      // 成功轮询次数
    uint32_t comm_timeouts = 0;         // read_event 超时
    uint32_t parse_failures = 0;        // JSON 解析失败
    uint32_t cache_rejected_frames = 0; // 缓存拒绝帧数
    uint32_t cache_rejected_dets = 0;   // 缓存拒绝检测框数
    uint32_t transport_exhausted = 0;   // 回放层/传输层耗尽次数

    // ── 风险与提示 ─────────────────────────────
    uint32_t risk_evaluations = 0;      // 调用 risk.evaluate 总次数
    uint32_t risk_triggered_total = 0;  // 触发风险的总次数
    char last_risk_level[12] = "none";  // "none"/"info"/"warning"/"critical"
    char last_proximity[12] = "far";    // "far"/"near"/"immediate"
    char last_alert_text[80] = "";      // 最后一次提示文本
    uint32_t last_alert_age_ms = 0;     // 距上次提示的毫秒数
    uint32_t last_risk_timestamp_ms = 0;

    // ── 音频硬件 ───────────────────────────────
    bool audio_unverified = true;       // 到货前始终 true
    uint32_t alerts_dispatched = 0;     // 已派发提示数
    uint32_t alerts_dropped = 0;        // 已丢弃提示数
    uint32_t queue_current = 0;         // 当前队列深度

    // ── 系统时间 ───────────────────────────────
    uint32_t uptime_ms = 0;             // 系统运行时间（采样时刻）
};

}  // namespace smart_glasses
