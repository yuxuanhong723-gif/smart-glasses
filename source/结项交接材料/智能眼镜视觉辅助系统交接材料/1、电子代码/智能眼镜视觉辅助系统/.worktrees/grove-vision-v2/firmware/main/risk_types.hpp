#pragma once

// ─────────────────────────────────────────────────────────────
// risk_types.hpp — 风险评估领域类型定义
//
// 所属模块：RiskEngine 风险引擎
// 职责：
//   - 定义风险等级（RiskLevel）
//   - 定义水平方向分区（RiskDirection）
//   - 定义视觉相对接近等级（RelativeProximity，仅面积+位置估计，非米级）
//   - 定义风险引擎单次评估的产出（RiskEvent）
//
// 本文件是风险语义的单一权威来源，被 risk_engine、relative_proximity、
// alert_manager 共同依赖；修改任何枚举值需全链路同步验证。
// ─────────────────────────────────────────────────────────────

#include <cstdint>

namespace smart_glasses {

/// 风险等级（数值递增对应优先级递增，供 AlertManager 映射提示优先级）。
enum class RiskLevel : uint8_t {
    kNone = 0,     ///< 无风险 — 不触发任何提示
    kInfo = 1,     ///< 低风险 — 仅语音提示（对应面积小/远距离场景）
    kWarning = 2,  ///< 中风险 — 语音 + 蜂鸣提示
    kCritical = 3, ///< 高风险 — 语音 + 多次蜂鸣
};

/// 水平方向分区（基于检测框中心在帧中的水平位置，画面三等分）。
/// 供语音提示方向措辞（左/中/右）与冷却去重键使用。
enum class RiskDirection : uint8_t {
    kLeft = 0,   ///< 目标中心位于画面左侧 0-33%
    kCenter = 1, ///< 目标中心位于画面中部 33-66%
    kRight = 2,  ///< 目标中心位于画面右侧 66-100%
};

/// 视觉相对接近等级（同 relative_proximity.hpp 中的定义）。
/// 仅基于框面积+底部位置估计，不是米级距离。
enum class RelativeProximity : uint8_t {
    kFar = 0,       ///< 远 — 默认静默
    kNear = 1,      ///< 接近 — 语音 + 1 次蜂鸣
    kImmediate = 2, ///< 很近 — 语音 + 3 次蜂鸣
};

/// 风险引擎每次评估产出的单一结果。
/// 如果没有触发风险，level == kNone。
struct RiskEvent {
    RiskLevel level;            // 最终风险等级（kNone 表示本次评估未触发）
    int category;               // 0=pedestrian, 1=vehicle, 2=obstacle
    RiskDirection direction;    // 目标相对用户的水平方向（左/中/右）
    float confidence;           // 检测置信度（0~1）
    uint32_t timestamp_ms;      // 事件时间戳（评估时刻，用于冷却/去重计时）
    /// 视觉相对接近等级（仅基于框面积和位置，不是米级距离）
    RelativeProximity proximity;
    /// 接近评分 [0, 1]，内部使用，不对用户输出
    float proximity_score;
    int box_x;                  // 触发框左上角 X（V2 输出坐标系）
    int box_y;                  // 触发框左上角 Y
    int box_width;              // 触发框宽度（像素）
    int box_height;             // 触发框高度（像素）
    /// 人类可读的原因，包含 "visual proximity" 和 "not meters"
    char reason[64];
};

}  // namespace smart_glasses
