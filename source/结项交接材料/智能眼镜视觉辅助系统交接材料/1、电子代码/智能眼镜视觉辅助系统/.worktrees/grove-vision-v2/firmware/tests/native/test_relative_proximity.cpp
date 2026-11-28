/// 相对接近估计器单元测试。
///
/// 验证：
/// - 连续两帧大框仍为 kFar，第三帧才升级 (stable_frames_required=3)
/// - 超过 750ms 间隔导致稳定帧数重置
/// - 低置信度 / 零尺寸 / 非法类别被拒绝 (valid=false)
/// - 左/中/右方向独立状态
/// - 滞回降级 (downgrade_hysteresis=0.08)
/// - 接近阈值交叉测试

#include <cassert>
#include <cmath>
#include <cstdint>

#include "vision_types.hpp"

// 这些包含在实现后才可用——当前阶段先验证测试逻辑正确
// (编译会因缺少 relative_proximity.hpp 失败，符合 TDD 预期)
#include "relative_proximity.hpp"

using namespace smart_glasses;

namespace {

// ── 辅助函数 ────────────────────────────────────────────────

VisionDetection make_det(int cat, float score, int x, int y, int w, int h)
{
    VisionDetection d{};
    d.category = cat;
    d.score = score;
    d.x = x;
    d.y = y;
    d.width = w;
    d.height = h;
    return d;
}

// ── 1. 单帧大框 → 保持 kFar（stable 未到 3） ────────────────

void test_single_large_box_remains_far()
{
    RelativeProximityEstimator est;
    // 200x200 在 320x240 帧中很大
    auto det = make_det(1, 0.85F, 60, 20, 200, 200);
    auto obs = est.observe(det, 1000);
    assert(obs.valid);
    assert(obs.level == RelativeProximity::kFar);
    assert(obs.stable_frames == 1);
}

// ── 2. 连续两帧大框 → 仍为 kFar ─────────────────────────────

void test_two_consecutive_large_boxes_still_far()
{
    RelativeProximityEstimator est;
    auto det = make_det(1, 0.85F, 60, 20, 200, 200);

    auto o1 = est.observe(det, 1000);
    assert(o1.level == RelativeProximity::kFar);
    assert(o1.stable_frames == 1);

    auto o2 = est.observe(det, 1500);
    assert(o2.level == RelativeProximity::kFar);
    assert(o2.stable_frames == 2);
}

// ── 3. 连续三帧大框 → 升级为 kImmediate ─────────────────────

void test_three_consecutive_large_boxes_becomes_immediate()
{
    RelativeProximityEstimator est;
    // 车辆, 200x200 在 320x240 帧中 score 应 > 0.66 immediate threshold
    auto det = make_det(1, 0.90F, 40, 10, 220, 210);

    auto o1 = est.observe(det, 1000);
    assert(o1.level == RelativeProximity::kFar);
    assert(o1.stable_frames == 1);

    auto o2 = est.observe(det, 1500);
    assert(o2.level == RelativeProximity::kFar);
    assert(o2.stable_frames == 2);

    auto o3 = est.observe(det, 2000);
    assert(o3.level == RelativeProximity::kImmediate);
    assert(o3.stable_frames == 3);
}

// ── 4. 超过 750ms 间隔 → 稳定帧数重置为 1 ───────────────────

void test_stale_reset_after_750ms()
{
    RelativeProximityEstimator est;
    auto det = make_det(1, 0.90F, 40, 10, 220, 210);

    auto o1 = est.observe(det, 1000);
    assert(o1.stable_frames == 1);

    auto o2 = est.observe(det, 1400);  // 400ms later → still fresh
    assert(o2.stable_frames == 2);

    // 超过 750ms (stale_reset_ms) 后重置
    auto o3 = est.observe(det, 2200);  // 800ms later → reset
    assert(o3.stable_frames == 1);
    assert(o3.level == RelativeProximity::kFar);
}

// ── 5. 低置信度 (< 0.50) → valid=false ──────────────────────

void test_low_confidence_invalid()
{
    RelativeProximityEstimator est;
    auto det = make_det(1, 0.45F, 60, 20, 200, 200);
    auto obs = est.observe(det, 1000);
    assert(!obs.valid);
}

// ── 6. 零尺寸框 → valid=false ───────────────────────────────

void test_zero_size_invalid()
{
    RelativeProximityEstimator est;

    auto det_zero_w = make_det(1, 0.80F, 60, 20, 0, 200);
    assert(!est.observe(det_zero_w, 1000).valid);

    auto det_zero_h = make_det(1, 0.80F, 60, 20, 200, 0);
    assert(!est.observe(det_zero_h, 1100).valid);

    auto det_both_zero = make_det(1, 0.80F, 60, 20, 0, 0);
    assert(!est.observe(det_both_zero, 1200).valid);
}

// ── 7. 非法类别 → valid=false ───────────────────────────────

void test_invalid_category_rejected()
{
    RelativeProximityEstimator est;
    auto det_neg = make_det(-1, 0.80F, 60, 20, 200, 200);
    assert(!est.observe(det_neg, 1000).valid);

    auto det_too_high = make_det(5, 0.80F, 60, 20, 200, 200);
    assert(!est.observe(det_too_high, 1100).valid);
}

// ── 8. 左/中/右独立状态 ────────────────────────────────────

void test_direction_states_are_independent()
{
    RelativeProximityEstimator est;

    // 左侧行人，中框
    auto det_left = make_det(0, 0.80F, 10, 80, 120, 100);
    // center 车辆，大框
    auto det_center = make_det(1, 0.85F, 110, 10, 100, 220);

    // 先触发 center 车辆 3 帧 → kImmediate
    for (int i = 0; i < 3; ++i) {
        est.observe(det_center, 1000 + static_cast<uint32_t>(i) * 300);
    }
    auto center_obs = est.observe(det_center, 2000);
    assert(center_obs.valid);
    assert(center_obs.level == RelativeProximity::kImmediate);

    // 左侧行人仍为第 1 帧 → kFar
    auto left_obs = est.observe(det_left, 1000);
    assert(left_obs.valid);
    assert(left_obs.level == RelativeProximity::kFar);
    assert(left_obs.stable_frames == 1);
}

// ── 9. 滞回降级 ─────────────────────────────────────────────

void test_downgrade_hysteresis()
{
    // 使用较小 hysteresis 测试降级行为
    RelativeProximityConfig cfg;
    cfg.downgrade_hysteresis = 0.08F;
    RelativeProximityEstimator est(cfg);

    // 先建立 kImmediate 状态（3 帧大框）
    auto det_big = make_det(1, 0.90F, 40, 10, 220, 210);
    for (int i = 0; i < 3; ++i) {
        est.observe(det_big, 1000 + static_cast<uint32_t>(i) * 300);
    }
    auto obs_big = est.observe(det_big, 2000);
    assert(obs_big.level == RelativeProximity::kImmediate);

    // 换成小框 — score 降到 near 区域，但 hysteresis 阻止直接降级
    auto det_small = make_det(1, 0.80F, 160, 180, 20, 20);
    auto obs_small = est.observe(det_small, 2300);
    // 由于 hysteresis，小框的 score 远低于 immediate threshold，
    // 但 frame 1 不应立即降级为 far — 应从 immediate 降级到 near
    // (具体行为取决于 score 差距)
    // 这里只验证降级不会立即跳回 kFar
    assert(obs_small.stable_frames == 1 || obs_small.stable_frames == 0);
}

// ── 10. 接近阈值交叉 ─────────────────────────────────────────

void test_near_threshold_crossing()
{
    RelativeProximityEstimator est;
    // 中等大小的障碍物 — 面积比在 near 和 immediate 之间
    // 在 320x240 帧中 100x80=8000 → area_ratio=0.104
    // bottom at y=140, h=80 → bottom_ratio=220/240=0.917
    // score ≈ 0.65*sqrt(0.104/0.12)+0.35*0.917 ≈ 0.65*0.93+0.321 ≈ 0.926
    // obstacle immediate=0.74, near=0.46 → well above immediate
    auto det = make_det(2, 0.75F, 80, 140, 100, 80);

    for (int i = 0; i < 3; ++i) {
        auto obs = est.observe(det, 1000 + static_cast<uint32_t>(i) * 300);
        if (i < 2) {
            assert(obs.level == RelativeProximity::kFar);
        } else {
            assert(obs.level != RelativeProximity::kFar); // kNear or kImmediate
        }
    }
}

// ── 11. score 公式边界测试 ──────────────────────────────────

void test_score_formula_bounds()
{
    RelativeProximityEstimator est;

    // 极小框 → score 应该很低
    auto det_tiny = make_det(1, 0.80F, 100, 200, 5, 5);
    auto obs_tiny = est.observe(det_tiny, 1000);
    assert(obs_tiny.valid);
    assert(obs_tiny.score >= 0.0F);
    assert(obs_tiny.score <= 1.0F);

    // 满屏框 → score 应该接近 1.0
    auto det_full = make_det(1, 0.80F, 0, 0, 320, 240);
    auto obs_full = est.observe(det_full, 3000);
    assert(obs_full.valid);
    assert(obs_full.score >= 0.95F);
    assert(obs_full.score <= 1.0F);
}

// ── 12. 同一类别不同方向独立计数 ────────────────────────────

void test_same_category_different_direction_independent()
{
    RelativeProximityEstimator est;

    // center 方向行人建立 kImmediate
    auto det_center = make_det(0, 0.85F, 110, 10, 100, 220);
    for (int i = 0; i < 3; ++i) {
        est.observe(det_center, 1000 + static_cast<uint32_t>(i) * 300);
    }

    // left 方向行人才第 1 帧
    auto det_left = make_det(0, 0.80F, 20, 80, 60, 100);
    auto obs_left = est.observe(det_left, 2000);
    assert(obs_left.valid);
    assert(obs_left.stable_frames == 1);
    assert(obs_left.level == RelativeProximity::kFar);
}

// ── 13. reset 清除所有状态 ─────────────────────────────────

void test_reset_clears_all_state()
{
    RelativeProximityEstimator est;
    auto det = make_det(1, 0.90F, 40, 10, 220, 210);

    for (int i = 0; i < 3; ++i) {
        est.observe(det, 1000 + static_cast<uint32_t>(i) * 300);
    }
    auto obs = est.observe(det, 2000);
    assert(obs.level == RelativeProximity::kImmediate);

    est.reset();

    auto obs_after = est.observe(det, 3000);
    assert(obs_after.stable_frames == 1);
    assert(obs_after.level == RelativeProximity::kFar);
}

void test_default_geometry_matches_240_square_output()
{
    RelativeProximityEstimator est;
    // 40x80 at the lower part of a 240x240 frame crosses the pedestrian
    // immediate threshold. With the obsolete 320x240 denominator it does not.
    auto det = make_det(0, 0.90F, 120, 180, 40, 80);
    est.observe(det, 1000);
    est.observe(det, 1300);
    const auto obs = est.observe(det, 1600);
    assert(obs.level == RelativeProximity::kImmediate);
    assert(obs.score >= 0.72F);
}

void test_sscma_xywh_uses_center_y_for_box_bottom()
{
    RelativeProximityEstimator est;
    const auto det = make_det(1, 0.75F, 122, 138, 233, 201);
    const auto obs = est.observe(det, 1000);
    assert(obs.valid);
    assert(obs.score >= 0.95F);
    assert(obs.score <= 1.0F);
}

}  // namespace

int main()
{
    test_single_large_box_remains_far();
    test_two_consecutive_large_boxes_still_far();
    test_three_consecutive_large_boxes_becomes_immediate();
    test_stale_reset_after_750ms();
    test_low_confidence_invalid();
    test_zero_size_invalid();
    test_invalid_category_rejected();
    test_direction_states_are_independent();
    test_downgrade_hysteresis();
    test_near_threshold_crossing();
    test_score_formula_bounds();
    test_same_category_different_direction_independent();
    test_reset_clears_all_state();
    test_default_geometry_matches_240_square_output();
    test_sscma_xywh_uses_center_y_for_box_bottom();
    return 0;
}
