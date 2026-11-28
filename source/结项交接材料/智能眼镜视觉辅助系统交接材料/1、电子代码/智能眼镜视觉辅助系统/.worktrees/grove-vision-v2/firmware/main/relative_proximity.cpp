// ─────────────────────────────────────────────────────────────
// relative_proximity.cpp — 视觉相对接近估计器实现
//
// 所属模块：RiskEngine 风险引擎（相对接近估计子模块）
// 系统职责（observe 单次观测流程）：
//   1. 合法性检查：低置信度/非法尺寸/非法类别的检测直接丢弃
//   2. 计算接近评分：0.65×面积项 + 0.35×底部位置项，截断到 [0,1]
//   3. 等级判定：按类别专属阈值 + 滞回带确定目标等级
//   4. 稳定帧判定：跨帧同等级连续 ≥3 帧才解除 kFar 压制
//   5. 过期重置：轨道 750ms 无更新则回落到 kFar
//
// 本模块是 RiskEngine 风险判断的前置输入，输出仅被 RiskEngine 消费。
// ─────────────────────────────────────────────────────────────

#include "relative_proximity.hpp"

#include <algorithm>
#include <cmath>

namespace smart_glasses {

RelativeProximityEstimator::RelativeProximityEstimator(
    const RelativeProximityConfig &config)
    : config_(config) {}

/// 对单个检测框做一次接近观测（完整流程见文件头第 1-5 步）。
ProximityObservation RelativeProximityEstimator::observe(
    const VisionDetection &det, uint32_t now_ms)
{
    ProximityObservation invalid{};
    invalid.valid = false;

    // ── 合法性检查 ──────────────────────────────────────
    if (det.score < config_.min_confidence) return invalid;
    if (det.width <= 0 || det.height <= 0) return invalid;
    if (det.category < 0 || det.category > 2) return invalid;

    // ── 计算 score 和方向 ───────────────────────────────
    const float score = compute_score(det);
    // SSCMA boxes use center-x, center-y, width, height (xywh).
    const int box_center_x = det.x;
    const RiskDirection dir = compute_direction(
        box_center_x, config_.frame_width);

    // 轨道下标 = 类别×3 + 方向，同一「类别+方向」共享一条跨帧轨道
    const size_t idx = track_index(det.category, dir);
    TrackState &track = tracks_[idx];

    // ── 过期检查 ────────────────────────────────────────
    const bool is_stale = (track.last_update_ms > 0) &&
        ((now_ms - track.last_update_ms) > config_.stale_reset_ms);

    if (is_stale) {
        track = TrackState{};  // 重置为 kFar
    }

    // ── 等级判定 ────────────────────────────────────────
    const RelativeProximity raw_level = classify(score, det.category, track);

    // ── 稳定帧计数 ──────────────────────────────────────
    if (raw_level == track.level) {
        // 同等级 → 累加稳定帧
        track.stable_frames++;
    } else {
        // 等级变化 → 重置计数
        track.stable_frames = 1;
        track.level = raw_level;
    }

    track.score = score;
    track.last_update_ms = now_ms;

    // ── 稳定帧不足时压制升级 ────────────────────────────
    RelativeProximity effective_level = track.level;
    if (track.stable_frames < config_.stable_frames_required) {
        // 还没达到所需稳定帧数 → 仍报告 kFar
        // （除非已经是 kFar，那就保持 kFar）
        if (effective_level != RelativeProximity::kFar) {
            effective_level = RelativeProximity::kFar;
        }
    }

    ProximityObservation obs{};
    obs.level = effective_level;
    obs.score = score;
    obs.stable_frames = track.stable_frames;
    obs.stable = track.stable_frames >= config_.stable_frames_required;
    obs.valid = true;
    return obs;
}

/// 清空全部轨道状态（回到 kFar），供测试与链路重置调用。
void RelativeProximityEstimator::reset()
{
    for (auto &t : tracks_) {
        t = TrackState{};
    }
}

/// 计算接近评分：0.65×sqrt(面积占比/0.12) + 0.35×底部位置占比，截断 [0,1]。
/// 面积占比越大（目标越大 → 越近）、框底越靠画面下方 → 评分越高。
float RelativeProximityEstimator::compute_score(
    const VisionDetection &det) const
{
    const float area_ratio =
        static_cast<float>(det.width * det.height) /
        static_cast<float>(config_.frame_width * config_.frame_height);

    // 框底中心（y + h/2）在画面中的竖向比例，越靠下越接近 1
    const float bottom_ratio =
        static_cast<float>(det.y + det.height / 2) /
        static_cast<float>(config_.frame_height);

    // score = 0.65 * sqrt(area_ratio / 0.12) + 0.35 * bottom_ratio
    // sqrt 归一化抑制面积大框的评分膨胀（0.12 为面积占比的经验参考基准）
    const float term_area = 0.65F * std::sqrt(area_ratio / 0.12F);
    const float term_bottom = 0.35F * bottom_ratio;
    const float raw = term_area + term_bottom;

    return std::max(0.0F, std::min(1.0F, raw));
}

/// 按框中心 X 将画面三等分，返回左/中/右方向分区。
RiskDirection RelativeProximityEstimator::compute_direction(
    int box_center_x, uint32_t frame_w)
{
    const uint32_t left_boundary = frame_w / 3;
    const uint32_t right_boundary = (frame_w * 2) / 3;

    if (box_center_x < static_cast<int>(left_boundary))
        return RiskDirection::kLeft;
    if (box_center_x < static_cast<int>(right_boundary))
        return RiskDirection::kCenter;
    return RiskDirection::kRight;
}

/// 「类别×方向」→ 一维轨道下标：category*3 + direction，共 9 条。
size_t RelativeProximityEstimator::track_index(int category,
                                                 RiskDirection dir)
{
    return static_cast<size_t>(category) * 3 +
           static_cast<size_t>(dir);
}

/// 将评分映射为接近等级，并应用降级滞回带抑制临界抖动。
/// score: 本次评分；category: 类别（选择专属阈值）；prev: 上一帧轨道状态。
/// 返回目标等级（kFar/kNear/kImmediate）。
RelativeProximity RelativeProximityEstimator::classify(
    float score, int category, const TrackState &prev) const
{
    const float near_th = config_.near_threshold[category];
    const float imm_th = config_.immediate_threshold[category];

    // 先按原始 score 判定目标等级
    RelativeProximity target;
    if (score >= imm_th) {
        target = RelativeProximity::kImmediate;
    } else if (score >= near_th) {
        target = RelativeProximity::kNear;
    } else {
        target = RelativeProximity::kFar;
    }

    // 滞回降级：当前等级为 kImmediate 想降为 kNear 时需要
    // score < imm_th - hysteresis
    if (prev.level == RelativeProximity::kImmediate &&
        target < RelativeProximity::kImmediate) {
        if (score >= imm_th - config_.downgrade_hysteresis) {
            return RelativeProximity::kImmediate;  // 保持，未跌破滞回带
        }
    }
    if (prev.level == RelativeProximity::kNear &&
        target < RelativeProximity::kNear) {
        if (score >= near_th - config_.downgrade_hysteresis) {
            return RelativeProximity::kNear;  // 保持
        }
    }

    return target;
}

}  // namespace smart_glasses
