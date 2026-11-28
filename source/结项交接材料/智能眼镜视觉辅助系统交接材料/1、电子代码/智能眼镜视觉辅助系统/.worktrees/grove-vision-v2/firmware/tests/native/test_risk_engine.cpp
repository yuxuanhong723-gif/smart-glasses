/// 风险引擎单元测试 — 视觉相对接近版本。
///
/// 验证：
/// - kImmediate → kCritical, kNear → kWarning, kFar → kNone
/// - 多目标排序（接近等级 > 类别 > 中心优先 > 置信度 > 面积）
/// - reason 中包含 "visual proximity" 和 "not meters"
/// - 冷却、过期、低置信度过滤

#include <cassert>
#include <cstring>

#include "risk_engine.hpp"

using smart_glasses::RelativeProximity;
using smart_glasses::RelativeProximityConfig;
using smart_glasses::RiskConfig;
using smart_glasses::RiskDirection;
using smart_glasses::RiskEngine;
using smart_glasses::RiskEvent;
using smart_glasses::RiskLevel;
using smart_glasses::VisionDetection;
using smart_glasses::VisionResult;

namespace {

/// 创建 "即时触发" 配置：stable_frames_required=1 使得单帧即可升级。
/// 用于不关心稳定帧计数机制的测试。
RelativeProximityConfig instant_config()
{
    RelativeProximityConfig cfg;
    cfg.stable_frames_required = 1;
    return cfg;
}

VisionResult make_result(const VisionDetection *dets, size_t count,
                         uint32_t timestamp_ms = 1000)
{
    VisionResult r{};
    r.timestamp_ms = timestamp_ms;
    r.detection_count = count;
    for (size_t i = 0; i < count && i < smart_glasses::kMaxVisionDetections; ++i)
        r.detections[i] = dets[i];
    return r;
}

VisionDetection ped(float score, int x, int y, int w, int h)
    { return {0, score, x, y, w, h}; }
VisionDetection veh(float score, int x, int y, int w, int h)
    { return {1, score, x, y, w, h}; }
VisionDetection obs(float score, int x, int y, int w, int h)
    { return {2, score, x, y, w, h}; }

// ── 1. 空结果 ────────────────────────────────────────────
void test_empty_result_returns_none()
{
    RiskEngine engine;
    RiskEvent e = engine.evaluate(make_result(nullptr, 0), 1000);
    assert(e.level == RiskLevel::kNone);
    assert(e.proximity == RelativeProximity::kFar);
}

// ── 2. 低置信度被过滤 ─────────────────────────────────────
void test_low_confidence_discarded()
{
    RiskConfig cfg;
    cfg.confidence_threshold = 0.50F;
    RiskEngine engine(cfg);
    const VisionDetection dets[] = {ped(0.49F, 100, 100, 200, 200)};
    RiskEvent e = engine.evaluate(make_result(dets, 1), 1000);
    assert(e.level == RiskLevel::kNone);
}

// ── 3. 过期结果 ───────────────────────────────────────────
void test_expired_result_ignored()
{
    RiskEngine engine;
    const VisionDetection dets[] = {ped(0.80F, 80, 60, 150, 150)};
    RiskEvent e = engine.evaluate(make_result(dets, 1, 1000), 4000);
    assert(e.level == RiskLevel::kNone);
}

// ── 4. 方向判定（使用大框确保触发） ──────────────────────
void test_left_direction()
{
    RiskEngine engine(RiskConfig{}, instant_config());
    // SSCMA x=60 是框中心，位于 240px 帧左侧。
    const VisionDetection dets[] = {ped(0.80F, 60, 120, 100, 200)};
    RiskEvent e = engine.evaluate(make_result(dets, 1), 1000);
    assert(e.level != RiskLevel::kNone);
    assert(e.direction == RiskDirection::kLeft);
}

void test_center_direction()
{
    RiskEngine engine(RiskConfig{}, instant_config());
    const VisionDetection dets[] = {ped(0.80F, 120, 120, 100, 220)};
    RiskEvent e = engine.evaluate(make_result(dets, 1), 1000);
    assert(e.level != RiskLevel::kNone);
    assert(e.direction == RiskDirection::kCenter);
}

void test_right_direction()
{
    RiskEngine engine(RiskConfig{}, instant_config());
    const VisionDetection dets[] = {ped(0.80F, 190, 120, 50, 210)};
    RiskEvent e = engine.evaluate(make_result(dets, 1), 1000);
    assert(e.level != RiskLevel::kNone);
    assert(e.direction == RiskDirection::kRight);
}

// ── 5. kImmediate 触发 kCritical（需 3 帧稳定） ──────────
void test_live_full_frame_box_uses_sscma_center_coordinates()
{
    RiskEngine engine(RiskConfig{}, instant_config());
    // Captured from Grove Vision AI V2: [122,138,233,201].
    const VisionDetection dets[] = {veh(0.75F, 122, 138, 233, 201)};
    const RiskEvent e = engine.evaluate(make_result(dets, 1), 1000);
    assert(e.level == RiskLevel::kCritical);
    assert(e.direction == RiskDirection::kCenter);
    assert(e.proximity == RelativeProximity::kImmediate);
}

void test_immediate_proximity_triggers_critical()
{
    RiskEngine engine;
    // 200×200=40000 在 240x240 中 → 大框，score≈1.0
    // 远高于所有类别的 immediate 阈值 → 第 3 帧升级为 kImmediate → kCritical
    const VisionDetection dets[] = {obs(0.75F, 60, 20, 200, 200)};

    // 帧 1: stable=1 < 3 → kFar → kNone
    RiskEvent e1 = engine.evaluate(make_result(dets, 1, 1000), 1000);
    assert(e1.level == RiskLevel::kNone);

    // 帧 2: stable=2 < 3 → kFar → kNone
    RiskEvent e2 = engine.evaluate(make_result(dets, 1, 1300), 1300);
    assert(e2.level == RiskLevel::kNone);

    // 帧 3: stable=3 → kImmediate → kCritical
    RiskEvent e3 = engine.evaluate(make_result(dets, 1, 1600), 1600);
    assert(e3.level == RiskLevel::kCritical);
    assert(e3.proximity == RelativeProximity::kImmediate);
    assert(e3.category == 2);
    assert(e3.proximity_score > 0.9F);
}

// ── 6. kFar 不触发 (远距) ──────────────────────────────────
void test_far_proximity_returns_none()
{
    RiskEngine engine;
    // 30×30=900, area_ratio=0.012, bottom at mid → score≈0.39
    // < 所有类别的 near 阈值 → kFar → kNone
    const VisionDetection dets[] = {ped(0.80F, 100, 100, 30, 30)};
    RiskEvent e = engine.evaluate(make_result(dets, 1), 1000);
    assert(e.level == RiskLevel::kNone);
    assert(e.proximity == RelativeProximity::kFar);
}

// ── 6b. 稳定远距目标仍保持静默 ────────────────────────────────
void test_stable_far_proximity_stays_silent()
{
    RiskEngine engine;
    const VisionDetection dets[] = {ped(0.80F, 100, 100, 30, 30)};
    assert(engine.evaluate(make_result(dets, 1, 1000), 1000).level == RiskLevel::kNone);
    assert(engine.evaluate(make_result(dets, 1, 1300), 1300).level == RiskLevel::kNone);
    RiskEvent e = engine.evaluate(make_result(dets, 1, 1600), 1600);
    assert(e.level == RiskLevel::kNone);
    assert(e.proximity == RelativeProximity::kFar);
}

// ── 7. 车辆优先级 > 行人（同等接近度） ─────────────────────
void test_vehicle_takes_priority_over_pedestrian()
{
    RiskEngine engine(RiskConfig{}, instant_config());
    // 两框都足够大 → 都是 kImmediate；车辆优先级更高
    const VisionDetection dets[] = {
        ped(0.90F, 100, 20, 120, 200),  // pedestrian
        veh(0.85F, 110, 10, 140, 210),  // vehicle
    };
    RiskEvent e = engine.evaluate(make_result(dets, 2), 1000);
    assert(e.category == 1);  // vehicle wins
}

// ── 8. 冷却去重 ───────────────────────────────────────────
void test_cooldown_prevents_repeat_alert()
{
    RiskEngine engine(RiskConfig{}, instant_config());
    const VisionDetection dets[] = {ped(0.80F, 100, 20, 120, 200)};
    RiskEvent e1 = engine.evaluate(make_result(dets, 1, 1000), 1000);
    assert(e1.level != RiskLevel::kNone);
    // 500ms 后同一类别+方向 → 冷却中
    RiskEvent e2 = engine.evaluate(make_result(dets, 1, 1500), 1500);
    assert(e2.level == RiskLevel::kNone);
}

// ── 9. 冷却到期后重新触发 ─────────────────────────────────
void test_cooldown_expired_allows_new_alert()
{
    RiskEngine engine(RiskConfig{}, instant_config());
    const VisionDetection dets[] = {ped(0.80F, 100, 20, 120, 200)};
    RiskEvent e1 = engine.evaluate(make_result(dets, 1, 1000), 1000);
    assert(e1.level != RiskLevel::kNone);
    // 冷却到 4500ms → 已过 3000ms cooldown
    RiskEvent e2 = engine.evaluate(make_result(dets, 1, 4500), 4500);
    assert(e2.level != RiskLevel::kNone);
}

// ── 10. 不同方向不受冷却影响 ──────────────────────────────
void test_different_direction_bypasses_cooldown()
{
    RiskEngine engine(RiskConfig{}, instant_config());
    // center 方向
    const VisionDetection center_det[] = {ped(0.80F, 90, 10, 100, 220)};
    RiskEvent e1 = engine.evaluate(make_result(center_det, 1, 1000), 1000);
    assert(e1.level != RiskLevel::kNone);
    assert(e1.direction == RiskDirection::kCenter);
    // left 方向 → 不同轨道
    const VisionDetection left_det[] = {ped(0.80F, 25, 20, 80, 210)};
    RiskEvent e2 = engine.evaluate(make_result(left_det, 1, 1100), 1100);
    assert(e2.level != RiskLevel::kNone);
    assert(e2.direction == RiskDirection::kLeft);
}

// ── 11. reason 包含 "visual proximity, not meters" ────────
void test_reason_contains_proximity_disclaimer()
{
    RiskEngine engine(RiskConfig{}, instant_config());
    const VisionDetection dets[] = {veh(0.92F, 40, 10, 200, 210)};
    RiskEvent e = engine.evaluate(make_result(dets, 1), 1000);
    assert(e.level != RiskLevel::kNone);
    assert(e.reason[0] != '\0');
    // 必须包含免责声明
    assert(std::strstr(e.reason, "not meters") != nullptr);
    // 不得包含米级单位
    assert(std::strstr(e.reason, "米") == nullptr);
}

// ── 12. kImmediate 优先于 kNear ───────────────────────────
void test_immediate_prioritized_over_near()
{
    // 使用较低的 immediate 阈值使大框更容易达到 kImmediate
    RelativeProximityConfig prox_cfg = instant_config();
    prox_cfg.immediate_threshold[0] = 0.50F;
    prox_cfg.near_threshold[0] = 0.30F;
    prox_cfg.immediate_threshold[1] = 0.50F;
    prox_cfg.near_threshold[1] = 0.30F;

    RiskEngine engine(RiskConfig{}, prox_cfg);

    // 中心车辆 kImmediate（大框）vs 左侧障碍物 kNear（中框）
    const VisionDetection dets[] = {
        obs(0.80F, 20, 80, 60, 80),    // left obstacle, medium
        veh(0.85F, 110, 10, 110, 200),  // center vehicle, large → kImmediate
    };
    RiskEvent e = engine.evaluate(make_result(dets, 2), 1000);
    // vehicle 应胜出（higher proximity level）
    assert(e.category == 1);
    assert(e.proximity == RelativeProximity::kImmediate);
}

// ── 13. reason 不含"米"字 ─────────────────────────────────
void test_reason_has_no_meter_units()
{
    RiskEngine engine(RiskConfig{}, instant_config());
    const VisionDetection dets[] = {obs(0.80F, 60, 20, 200, 200)};
    RiskEvent e = engine.evaluate(make_result(dets, 1), 1000);
    assert(std::strstr(e.reason, "not meters") != nullptr);
}

// ── 14. 连续帧使 kNear 奏效 ───────────────────────────────
void test_near_proximity_with_stable_frames()
{
    RelativeProximityConfig prox_cfg;
    // 让行人更容易达到 kNear
    prox_cfg.near_threshold[0] = 0.40F;
    prox_cfg.immediate_threshold[0] = 0.85F;
    prox_cfg.stable_frames_required = 3;

    RiskEngine engine(RiskConfig{}, prox_cfg);

    // 60×50=3000, area_ratio=0.039, bottom_ratio at y=100: (100+50)/240=0.625
    // score ≈ 0.65*sqrt(0.039/0.12)+0.35*0.625 = 0.65*0.57+0.219 = 0.371+0.219 = 0.590
    // > 0.40 near_threshold → raw level = kNear
    const VisionDetection dets[] = {ped(0.80F, 120, 100, 60, 50)};

    // 第 1-2 帧: stable_frames < 3 → effective = kFar
    RiskEvent e1 = engine.evaluate(make_result(dets, 1, 1000), 1000);
    assert(e1.level == RiskLevel::kNone);  // kFar → kNone

    RiskEvent e2 = engine.evaluate(make_result(dets, 1, 1300), 1300);
    assert(e2.level == RiskLevel::kNone);  // still kFar

    // 第 3 帧: stable_frames = 3 → effective = kNear → kWarning
    RiskEvent e3 = engine.evaluate(make_result(dets, 1, 1600), 1600);
    assert(e3.level == RiskLevel::kWarning);
    assert(e3.proximity == RelativeProximity::kNear);
}

// ── 15. 细长框被判车辆 → 形状修正为行人 ──────────────────
void test_tall_vehicle_box_reclassified_as_pedestrian()
{
    // 使用足够大的框触发 kImmediate，且低阈值确保风险被评估
    RelativeProximityConfig prox_cfg = instant_config();
    prox_cfg.immediate_threshold[0] = 0.50F;
    prox_cfg.near_threshold[0] = 0.30F;
    prox_cfg.immediate_threshold[1] = 0.50F;
    prox_cfg.near_threshold[1] = 0.30F;
    RiskEngine engine(RiskConfig{}, prox_cfg);
    // 细长框 h/w = 210/100 = 2.1 > 1.6，置信度 0.70 < 0.85 → 形状修正为行人
    const VisionDetection dets[] = {veh(0.70F, 100, 10, 100, 210)};
    RiskEvent e = engine.evaluate(make_result(dets, 1), 1000);
    assert(e.level != RiskLevel::kNone);
    assert(e.category == 0);  // 被修正为 pedestrian
}

// ── 16. 高置信度车辆不修正（信任模型）─────────────────────
void test_high_confidence_vehicle_not_reclassified()
{
    RelativeProximityConfig prox_cfg = instant_config();
    prox_cfg.immediate_threshold[0] = 0.50F;
    prox_cfg.near_threshold[0] = 0.30F;
    prox_cfg.immediate_threshold[1] = 0.50F;
    prox_cfg.near_threshold[1] = 0.30F;
    RiskEngine engine(RiskConfig{}, prox_cfg);
    // 置信度 0.90 >= 0.85 → 不形状修正，保持 vehicle
    const VisionDetection dets[] = {veh(0.90F, 100, 10, 100, 210)};
    RiskEvent e = engine.evaluate(make_result(dets, 1), 1000);
    assert(e.level != RiskLevel::kNone);
    assert(e.category == 1);  // 保持 vehicle
}

// ── 17. 方正车辆框不修正 ─────────────────────────────────
void test_wide_vehicle_box_not_reclassified()
{
    RelativeProximityConfig prox_cfg = instant_config();
    prox_cfg.immediate_threshold[0] = 0.50F;
    prox_cfg.near_threshold[0] = 0.30F;
    prox_cfg.immediate_threshold[1] = 0.50F;
    prox_cfg.near_threshold[1] = 0.30F;
    RiskEngine engine(RiskConfig{}, prox_cfg);
    // 方正框 h/w = 200/200 = 1.0 <= 1.6，置信度低也不修正
    const VisionDetection dets[] = {veh(0.70F, 100, 20, 200, 200)};
    RiskEvent e = engine.evaluate(make_result(dets, 1), 1000);
    assert(e.level != RiskLevel::kNone);
    assert(e.category == 1);  // 保持 vehicle
}

}  // namespace

int main()
{
    test_empty_result_returns_none();
    test_low_confidence_discarded();
    test_expired_result_ignored();
    test_left_direction();
    test_center_direction();
    test_right_direction();
    test_live_full_frame_box_uses_sscma_center_coordinates();
    test_immediate_proximity_triggers_critical();
    test_far_proximity_returns_none();
    test_stable_far_proximity_stays_silent();
    test_vehicle_takes_priority_over_pedestrian();
    test_cooldown_prevents_repeat_alert();
    test_cooldown_expired_allows_new_alert();
    test_different_direction_bypasses_cooldown();
    test_reason_contains_proximity_disclaimer();
    test_immediate_prioritized_over_near();
    test_reason_has_no_meter_units();
    test_near_proximity_with_stable_frames();
    test_tall_vehicle_box_reclassified_as_pedestrian();
    test_high_confidence_vehicle_not_reclassified();
    test_wide_vehicle_box_not_reclassified();
    return 0;
}
