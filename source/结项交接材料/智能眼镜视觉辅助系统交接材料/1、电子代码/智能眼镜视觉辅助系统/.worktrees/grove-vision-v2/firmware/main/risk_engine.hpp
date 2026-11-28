#pragma once

// ─────────────────────────────────────────────────────────────
// risk_engine.hpp — 风险评估引擎
//
// 所属模块：RiskEngine 风险引擎（risk_engine / relative_proximity）
// 系统职责：
//   - 接收 V2 检测结果（VisionResult），产出 0 或 1 个 RiskEvent
//   - 多目标仲裁：接近等级 → 类别优先级 → 中心优先 → 置信度 → 面积
//   - 框形状辅助类别修正（细长框判车辆 → 行人，仅中低置信度触发）
//   - 冷却去重：同类别+同方向在 cooldown_ms 内不重复播报
//   - 输出 reason 字符串明确标注 "visual proximity, not meters"
//
// 位于数据链路中段：上游 VisionResultCache，下游 AlertManager。
// 本引擎只做计算决策，不直接驱动任何外设。
// ─────────────────────────────────────────────────────────────

#include <cstdint>

#include "relative_proximity.hpp"
#include "risk_types.hpp"
#include "vision_types.hpp"

namespace smart_glasses {

/// 风险引擎可调参数。
/// 面积阈值已废弃（由 RelativeProximityEstimator 的类别专属阈值取代），
/// 保留用于兼容但实际不再使用。
struct RiskConfig {
    float confidence_threshold = 0.40F;   // 低于此值的检测被忽略（原 0.50，降阈值提升行人召回）
    uint32_t result_expiry_ms = 2000;      // 超过此帧龄的结果忽略
    uint32_t cooldown_ms = 3000;           // 同类别+同方向的最小播报间隔
    uint32_t frame_width = 240;            // Grove V2 当前输出坐标系宽度
    uint32_t frame_height = 240;
    float shape_tall_as_pedestrian_ratio = 1.6F;  // h/w 超过此值且判为车辆 → 按行人处理（细长框，用户实测最优值）
    float shape_fix_max_confidence = 0.85F;       // 仅对低于此置信度的检测做形状修正（高置信信任模型）

    // 已废弃：面积阈值由 RelativeProximityConfig 管理
    uint32_t area_near_threshold = 4000;
    uint32_t area_far_threshold = 1000;
};

/// 风险评估引擎。
///
/// 输入 VisionResult 和 RelativeProximityEstimator，输出 ≤1 RiskEvent。
///
/// 规则（优先级从高到低）：
/// - 忽略 kFar 和无效观测（valid=false）
/// - 多目标按：接近等级 → category_priority → 中心优先 → 置信度 → 面积
/// - 同一 category+direction 在 cooldown_ms 内不重复播报
/// - kImmediate → kCritical, kNear → kWarning, kFar → kNone
/// - reason 中明确标注 "visual proximity, not meters"
/// - **不输出**米级距离或真实物理单位
class RiskEngine {
public:
    /// config: 风险引擎参数
    /// prox_config: 相对接近估计器参数
    explicit RiskEngine(const RiskConfig &config = RiskConfig{},
                        const RelativeProximityConfig &prox_config = RelativeProximityConfig{});

    /// 对一个 VisionResult 进行评估，返回 0 或 1 个 RiskEvent。
    /// now_ms 用于帧龄检查和冷却计时。
    RiskEvent evaluate(const VisionResult &result, uint32_t now_ms);

    /// 手动重置所有冷却计时器和接近轨道（测试用）。
    void reset();

    /// 获取内部接近估计器引用（用于测试和状态查询）。
    RelativeProximityEstimator &proximity_estimator() { return proximity_; }
    const RelativeProximityEstimator &proximity_estimator() const { return proximity_; }

private:
    /// 单条冷却记录：某「类别+方向」组合在下一次允许播报的时间点前保持静默。
    struct CooldownEntry {
        int category;             // 冷却的类别索引（0/1/2）
        RiskDirection direction;  // 冷却的水平方向
        uint32_t next_allowed_ms; // 该组合允许再次播报的毫秒时间戳
    };

    /// 按框中心 X 三分画面，返回左/中/右方向分区。
    RiskDirection compute_direction(int box_center_x) const;
    /// 方向枚举 → 英文标签（用于 reason 字符串）。
    const char *direction_label(RiskDirection d) const;
    /// 类别索引 → 英文标签（用于 reason 字符串）。
    const char *category_label(int cat) const;
    /// 类别优先级：vehicle=0 最高，pedestrian=1，obstacle=2 最低。
    static int category_priority(int cat);

    /// 目标排序比较器。
    struct Candidate {
        int index;
        RelativeProximity proximity;
        float proximity_score;
        int category;
        float confidence;
        uint32_t area;
        RiskDirection direction;
        int priority;
        bool stable;
    };

    RiskConfig config_;                 // 引擎可调参数（阈值/帧龄/冷却/形状修正）
    RelativeProximityEstimator proximity_; // 相对接近估计器（类别专属阈值判定）
    CooldownEntry cooldowns_[9];  // 冷却表（3 类别 × 3 方向，固定容量 9）
    uint8_t cooldown_count_ = 0;  // 当前已占用的冷却表项数（0-9）
};

}  // namespace smart_glasses
