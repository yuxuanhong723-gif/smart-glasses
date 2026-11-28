#pragma once

// ─────────────────────────────────────────────────────────────
// vision_v2_protocol.hpp — SSCMA INVOKE 协议解析（声明）
//
// 所属模块：V2 数据链路第一环（传输层之后，缓存层之前）
// 职责：把 SSCMA 异步 AT+INVOKE 事件的 JSON 文本解析为 VisionResult。
// 使用方：VisionAiV2Service（后台轮询任务）
// 实现见 vision_v2_protocol.cpp。
// ─────────────────────────────────────────────────────────────

#include <cstddef>

#include "vision_types.hpp"

namespace smart_glasses {

/// 解析 SSCMA 异步 AT+INVOKE JSON 事件。
///
/// 协议约定框格式为 [x, y, width, height, score_percent, target]，
/// 其中 score_percent 为 0~100 的百分比，target 为类别索引。
/// 本函数只做解析与校验，不持有状态，可安全地被任意任务调用。
///
/// 参数:
///   payload      原始 JSON 文本（不要求以 '\0' 结尾，按字节读取）
///   payload_size payload 的字节数
///   out_result   解析成功时写入的 VisionResult（仅当返回 true 时有效）
///
/// 返回值:
///   true  — 解析成功，out_result 已填充（perf + boxes）
///   false — 解析失败（非法 JSON、缺少 name/INVOKE、code≠0、
///            字段缺失、数值越界或框数超限等）
bool parse_v2_invoke_event(const char *payload, size_t payload_size, VisionResult *out_result);

}  // namespace smart_glasses
