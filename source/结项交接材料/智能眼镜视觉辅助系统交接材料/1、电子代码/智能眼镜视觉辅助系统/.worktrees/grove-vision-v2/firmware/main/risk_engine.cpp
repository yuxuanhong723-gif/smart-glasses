// ─────────────────────────────────────────────────────────────
// risk_engine.cpp — 风险评估引擎实现
//
// 所属模块：RiskEngine 风险引擎
// 系统职责（evaluate 单帧决策流程）：
//   1. 空结果 / 帧龄过期（>2000ms）直接返回 kNone
//   2. 置信度预过滤（<0.40 丢弃）
//   3. 框形状辅助类别修正（细长框 h/w>1.6 且判车辆 → 行人，仅 score<0.85）
//   4. 逐框调用 RelativeProximityEstimator 获得接近观测
//   5. 多目标排序仲裁，取最优候选
//   6. 稳定帧 + 非 kFar + 冷却通过后才产出 RiskEvent
//   7. reason 字符串统一标注 "visual proximity, not meters"
//
// 全部输入来自 VisionResultCache，输出流向 AlertManager，纯决策无外设操作。
// ─────────────────────────────────────────────────────────────

#include "risk_engine.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace smart_glasses {
namespace {

/// RiskLevel ← RelativeProximity 映射。
/// kFar → kNone（不触发）, kNear → kWarning, kImmediate → kCritical。
/// 注意：kFar 分支实际由 evaluate 提前过滤，此处兜底为 kInfo。
RiskLevel proximity_to_risk(RelativeProximity p)
{
    switch (p) {
    case RelativeProximity::kImmediate: return RiskLevel::kCritical;
    case RelativeProximity::kNear:      return RiskLevel::kWarning;
    default:                            return RiskLevel::kInfo;
    }
}

}  // namespace

RiskEngine::RiskEngine(const RiskConfig &config,
                       const RelativeProximityConfig &prox_config)
    : config_(config), proximity_(prox_config) {}

/// 对一帧检测结果执行完整风险评估（决策流程见文件头 1-7 步）。
/// 返回的 RiskEvent 默认置为 kNone，仅在确实触发时填充具体字段。
RiskEvent RiskEngine::evaluate(const VisionResult &result, uint32_t now_ms)
{
    RiskEvent none{};  // 先构造一个空事件：level=kNone 表示「本次不触发」
    none.level = RiskLevel::kNone;
    none.proximity = RelativeProximity::kFar;
    none.proximity_score = 0.0F;

    // 空结果
    if (result.detection_count == 0) return none;

    // 过期保护
    const uint32_t age = (now_ms > result.timestamp_ms)
                             ? (now_ms - result.timestamp_ms) : 0;
    if (age > config_.result_expiry_ms) return none;

    // 收集所有候选：对每个框计算接近观测
    Candidate candidates[smart_glasses::kMaxVisionDetections];
    size_t cand_count = 0;

    for (size_t i = 0; i < result.detection_count; ++i) {
        auto d = result.detections[i];

        // 置信度预过滤
        if (d.score < config_.confidence_threshold) continue;

        // 框形状辅助类别修正（V2 二类输出 7 通道时固件解析可能错位 category）：
        // - 行人站立时细长：height/width 通常 > 1.6
        // - 车辆侧视方正：height/width 通常 0.6 ~ 1.3
        // 竖长框被判为车辆 → 极可能是行人，按形状修正为 pedestrian。
        // 仅在模型置信度处于中低区间时触发（< shape_fix_max_confidence），
        // 高置信度结果信任模型分类，避免误伤确凿的车辆。
        if (d.width > 0 &&
            d.score < config_.shape_fix_max_confidence) {
            const float hw_ratio = static_cast<float>(d.height) / static_cast<float>(d.width);
            if (d.category == 1 && hw_ratio > config_.shape_tall_as_pedestrian_ratio) {
                d.category = 0;
            }
        }

        // 接近观测
        const auto obs = proximity_.observe(d, now_ms);
        if (!obs.valid) continue;

        // kFar 不触发风险，但仍参与排序（为其他框让路）
        // 注意：kFar 的候选也会被收集，但优先级最低

        // SSCMA reports xywh with x/y at the box center.
        const int box_center_x = d.x;
        const RiskDirection dir = compute_direction(box_center_x);
        const uint32_t area = static_cast<uint32_t>(d.width) *
                              static_cast<uint32_t>(d.height);

        candidates[cand_count++] = {
            static_cast<int>(i),
            obs.level,
            obs.score,
            d.category,
            d.score,
            area,
            dir,
            category_priority(d.category),
            obs.stable,
        };
    }

    if (cand_count == 0) return none;

    // 排序 — 按计划书指定的多目标规则：
    // 1. 接近等级（kImmediate > kNear > kFar）
    // 2. 类别优先级（vehicle > pedestrian > obstacle）
    // 3. 中心方向优先（kCenter > kLeft/kRight）
    // 4. 置信度降序
    // 5. 面积降序
    std::sort(candidates, candidates + cand_count,
              [](const Candidate &a, const Candidate &b) {
                  // 1. 更近的等级优先
                  if (a.proximity != b.proximity)
                      return static_cast<uint8_t>(a.proximity) >
                             static_cast<uint8_t>(b.proximity);
                  // 2. vehicle > pedestrian > obstacle
                  if (a.priority != b.priority)
                      return a.priority < b.priority;
                  // 3. center 优先
                  const int a_center_bonus =
                      (a.direction == RiskDirection::kCenter) ? 1 : 0;
                  const int b_center_bonus =
                      (b.direction == RiskDirection::kCenter) ? 1 : 0;
                  if (a_center_bonus != b_center_bonus)
                      return a_center_bonus > b_center_bonus;
                  // 4. 置信度降序
                  if (a.confidence != b.confidence)
                      return a.confidence > b.confidence;
                  // 5. 面积降序
                  return a.area > b.area;
              });

    // 取最优先的候选（排序后下标 0 即为综合最高优先级目标）
    const auto &best = candidates[0];

    // 未稳定或仍为 kFar 都不触发。
    // 稳定帧不足说明目标等级可能是单帧抖动；kFar 属于远处目标不构成风险。
    if (!best.stable || best.proximity == RelativeProximity::kFar) return none;

    // 冷却检查：同一「类别+方向」最近播报过则静默（防止同一目标连续轰炸）。
    // 命中冷却且未到期 → 直接返回；命中但已到期 → 清除该表项以便重新计时。
    for (uint8_t i = 0; i < cooldown_count_; ++i) {
        if (cooldowns_[i].category == best.category &&
            cooldowns_[i].direction == best.direction) {
            if (now_ms < cooldowns_[i].next_allowed_ms) {
                return none;
            }
            cooldowns_[i] = cooldowns_[cooldown_count_ - 1];
            --cooldown_count_;
            break;
        }
    }

    // 映射风险等级
    const RiskLevel level = proximity_to_risk(best.proximity);
    // det 复制自原始检测，但类别用候选里经形状修正后的 best.category
    auto det = result.detections[best.index];
    det.category = best.category;

    // 写 reason — 必须包含 "visual proximity" 和 "not meters"
    // 语义约束：接近等级是基于面积/位置的相对量，绝不能表述为真实距离。
    const char *prox_str = "far";
    if (best.proximity == RelativeProximity::kNear) prox_str = "near";
    else if (best.proximity == RelativeProximity::kImmediate) prox_str = "immediate";

    // 精简格式以适配 64 字节缓冲区
    std::snprintf(
        none.reason, sizeof(none.reason),
        "%s %s %s (prox=%.2f, not meters)",
        prox_str,
        category_label(det.category),
        direction_label(best.direction),
        static_cast<double>(best.proximity_score));

    // 记录冷却：本次播报后，同「类别+方向」在 cooldown_ms 内不再重复。
    // 表满（9 项全占）时丢弃新记录，优先保证功能可用性。
    if (cooldown_count_ < 9) {
        cooldowns_[cooldown_count_++] = {
            best.category, best.direction,
            now_ms + config_.cooldown_ms
        };
    }

    none.level = level;
    none.category = det.category;
    none.direction = best.direction;
    none.confidence = det.score;
    none.proximity = best.proximity;
    none.proximity_score = best.proximity_score;
    none.box_x = det.x;
    none.box_y = det.y;
    none.box_width = det.width;
    none.box_height = det.height;
    none.timestamp_ms = now_ms;
    return none;
}

/// 清空冷却表与接近轨道，回到初始状态（测试与链路重建时使用）。
void RiskEngine::reset()
{
    cooldown_count_ = 0;
    proximity_.reset();
}

RiskDirection RiskEngine::compute_direction(int box_center_x) const
{
    const uint32_t left_boundary = config_.frame_width / 3;
    const uint32_t right_boundary = (config_.frame_width * 2) / 3;

    if (box_center_x < static_cast<int>(left_boundary))
        return RiskDirection::kLeft;
    if (box_center_x < static_cast<int>(right_boundary))
        return RiskDirection::kCenter;
    return RiskDirection::kRight;
}

const char *RiskEngine::direction_label(RiskDirection d) const
{
    switch (d) {
    case RiskDirection::kLeft:   return "left";
    case RiskDirection::kCenter: return "center";
    case RiskDirection::kRight:  return "right";
    }
    return "unknown";
}

const char *RiskEngine::category_label(int cat) const
{
    switch (cat) {
    case 0: return "pedestrian";
    case 1: return "vehicle";
    case 2: return "obstacle";
    }
    return "unknown";
}

int RiskEngine::category_priority(int cat)
{
    if (cat == 1) return 0; // vehicle 最高
    if (cat == 0) return 1; // pedestrian
    return 2;               // obstacle
}

}  // namespace smart_glasses
