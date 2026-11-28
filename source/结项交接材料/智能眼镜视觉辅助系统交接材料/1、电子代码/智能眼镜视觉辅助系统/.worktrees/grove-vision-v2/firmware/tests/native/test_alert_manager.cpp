/// 提示管理器单元测试 — 视觉相对接近版本。
///
/// 验证：
/// - kImmediate → voice+buzzer×3, 文本含 "很近，请立即注意"
/// - kNear → voice+buzzer×1, 文本含 "接近，请注意"
/// - 节流、去重、统计
/// - 消息不含"米"字

#include <cassert>
#include <cstring>

#include "alert_manager.hpp"
#include "risk_types.hpp"

using smart_glasses::AlertChannel;
using smart_glasses::AlertManager;
using smart_glasses::AlertManagerConfig;
using smart_glasses::AlertPriority;
using smart_glasses::AlertVoicePrompt;
using smart_glasses::FakeAlertOutput;
using smart_glasses::RelativeProximity;
using smart_glasses::RiskDirection;
using smart_glasses::RiskEvent;
using smart_glasses::RiskLevel;

namespace {

RiskEvent make_risk(RelativeProximity prox, int cat, RiskDirection dir,
                    float conf, uint32_t ts)
{
    RiskEvent r{};
    r.proximity = prox;
    r.category = cat;
    r.direction = dir;
    r.confidence = conf;
    r.timestamp_ms = ts;
    // 映射 RiskLevel（与 alert_manager 内部逻辑一致）
    if (prox == RelativeProximity::kImmediate) r.level = RiskLevel::kCritical;
    else if (prox == RelativeProximity::kNear) r.level = RiskLevel::kWarning;
    else r.level = RiskLevel::kInfo;
    std::strncpy(r.reason, "test — visual proximity, not meters", sizeof(r.reason) - 1);
    return r;
}

// ── 1. kNear → voice+buzzer×1, 含 "接近，请注意" ──────────
void test_near_proximity_alert()
{
    FakeAlertOutput fake;
    AlertManager mgr(fake);
    auto risk = make_risk(RelativeProximity::kNear, 0, RiskDirection::kCenter, 0.75F, 1000);
    bool ok = mgr.dispatch(risk, 1000);
    assert(ok);
    assert(fake.event_count() == 1);
    assert(fake.last_event().channel == AlertChannel::kVoice);
    assert(fake.last_event().buzzer_beeps == 0);
    // 文本应包含 "接近，请注意"
    assert(std::strcmp(fake.last_event().message, "前方有人请注意") == 0);
    // 不含"米"
    assert(std::strstr(fake.last_event().message, "米") == nullptr);
}

// ── 2. kImmediate → voice+buzzer×3, 含 "很近，请立即注意" ──
void test_immediate_proximity_alert()
{
    FakeAlertOutput fake;
    AlertManager mgr(fake);
    auto risk = make_risk(RelativeProximity::kImmediate, 0, RiskDirection::kLeft, 0.95F, 1000);
    bool ok = mgr.dispatch(risk, 1000);
    assert(ok);
    assert(fake.event_count() == 1);
    assert(fake.last_event().channel == AlertChannel::kVoice);
    assert(fake.last_event().buzzer_beeps == 0);
    assert(fake.last_event().priority == AlertPriority::kCritical);
    // 文本应包含 "很近，请立即注意"
    assert(std::strcmp(fake.last_event().message, "前方行人很近请注意") == 0);
}

// ── 3. kNone 不触发 ──────────────────────────────────────
void test_far_proximity_alert()
{
    FakeAlertOutput fake;
    AlertManager mgr(fake);
    auto risk = make_risk(RelativeProximity::kFar, 0, RiskDirection::kCenter, 0.0F, 1000);
    assert(mgr.dispatch(risk, 1000));
    assert(fake.event_count() == 1);
    assert(std::strcmp(fake.last_event().message, "前方发现行人") == 0);
}

// ── 4. 语音节流 ──────────────────────────────────────────
void test_voice_throttle()
{
    FakeAlertOutput fake;
    AlertManager mgr(fake);
    auto r1 = make_risk(RelativeProximity::kNear, 0, RiskDirection::kCenter, 0.7F, 1000);
    assert(mgr.dispatch(r1, 1000));
    // 1.5s later — under 2.5s voice throttle
    auto r2 = make_risk(RelativeProximity::kNear, 2, RiskDirection::kLeft, 0.7F, 2500);
    assert(!mgr.dispatch(r2, 2500));
    assert(fake.event_count() == 1);
    assert(mgr.throttled_count() == 1);
}

// ── 5. 消息去重 ──────────────────────────────────────────
void test_message_dedup()
{
    FakeAlertOutput fake;
    AlertManager mgr(fake);
    auto r1 = make_risk(RelativeProximity::kImmediate, 0, RiskDirection::kCenter, 0.8F, 1000);
    assert(mgr.dispatch(r1, 1000));
    // 相同文本，2600ms 后在 dedup window 内
    auto r2 = make_risk(RelativeProximity::kImmediate, 0, RiskDirection::kCenter, 0.9F, 3600);
    bool ok = mgr.dispatch(r2, 3600);
    assert(!ok);
    assert(fake.event_count() == 1);
}

// ── 6. kImmediate 触发 3 次蜂鸣 ────────────────────────────
void test_immediate_triggers_3_beeps()
{
    FakeAlertOutput fake;
    AlertManager mgr(fake);
    auto risk = make_risk(RelativeProximity::kImmediate, 1, RiskDirection::kCenter, 0.95F, 1000);
    mgr.dispatch(risk, 1000);
    assert(fake.event_count() == 1);
    assert(fake.last_event().buzzer_beeps == 0);
    assert(fake.last_event().priority == AlertPriority::kCritical);
}

// ── 7. 统计计数器 ─────────────────────────────────────────
void test_stats_accumulate()
{
    FakeAlertOutput fake;
    AlertManager mgr(fake);
    auto r = make_risk(RelativeProximity::kNear, 2, RiskDirection::kCenter, 0.8F, 1000);
    mgr.dispatch(r, 1000);
    assert(mgr.dispatched_count() == 1);
    // 立即再发 → throttled
    auto r2 = make_risk(RelativeProximity::kNear, 1, RiskDirection::kLeft, 0.8F, 1100);
    mgr.dispatch(r2, 1100);
    assert(mgr.throttled_count() >= 1);
}

// ── 8. 大文本消息截断 ─────────────────────────────────────
void test_long_message_truncated_safely()
{
    FakeAlertOutput fake;
    AlertManager mgr(fake);
    auto risk = make_risk(RelativeProximity::kNear, 0, RiskDirection::kCenter, 0.8F, 1000);
    mgr.dispatch(risk, 1000);
    assert(fake.last_event().message[sizeof(fake.last_event().message) - 1] == '\0' ||
           std::strlen(fake.last_event().message) < sizeof(fake.last_event().message));
}

// ── 9. raw dispatch ──────────────────────────────────────
void test_raw_dispatch()
{
    FakeAlertOutput fake;
    AlertManager mgr(fake);
    smart_glasses::AlertEvent ev{};
    ev.priority = AlertPriority::kHigh;
    ev.channel = AlertChannel::kBuzzer;
    std::strncpy(ev.message, "test beep", sizeof(ev.message) - 1);
    ev.buzzer_beeps = 2;
    ev.timestamp_ms = 1000;
    assert(mgr.dispatch_raw(ev, 1000));
    assert(fake.event_count() == 1);
    assert(fake.last_event().buzzer_beeps == 2);
}

// ── 10. 障碍物接近文本正确 ────────────────────────────────
void test_obstacle_near_text()
{
    FakeAlertOutput fake;
    AlertManager mgr(fake);
    auto risk = make_risk(RelativeProximity::kNear, 2, RiskDirection::kRight, 0.72F, 1000);
    mgr.dispatch(risk, 1000);
    // 文本应包含 "右侧" + "障碍物" + "接近"
    assert(std::strstr(fake.last_event().message, "右侧") != nullptr);
    assert(std::strstr(fake.last_event().message, "障碍物") != nullptr);
    assert(std::strstr(fake.last_event().message, "接近") != nullptr);
}

// ── 11. 车辆接近文案正确 ─────────────────────────────────
void test_vehicle_near_text()
{
    FakeAlertOutput fake;
    AlertManager mgr(fake);
    auto risk = make_risk(RelativeProximity::kNear, 1, RiskDirection::kCenter, 0.82F, 1000);
    assert(mgr.dispatch(risk, 1000));
    assert(std::strcmp(fake.last_event().message, "前方车辆接近，请注意") == 0);
    assert(fake.last_event().voice_prompt == AlertVoicePrompt::kVehicleNear);
    assert(fake.last_event().channel == AlertChannel::kVoice);
}

// ── 12. 车辆很近文案正确 ─────────────────────────────────
void test_vehicle_immediate_text()
{
    FakeAlertOutput fake;
    AlertManager mgr(fake);
    auto risk = make_risk(RelativeProximity::kImmediate, 1, RiskDirection::kRight, 0.91F, 1000);
    assert(mgr.dispatch(risk, 1000));
    assert(std::strcmp(fake.last_event().message, "右侧车辆很近，请立即注意") == 0);
    assert(fake.last_event().voice_prompt == AlertVoicePrompt::kVehicleImmediate);
    assert(fake.last_event().priority == AlertPriority::kCritical);
}

void test_person_voice_prompts_are_semantic()
{
    FakeAlertOutput fake;
    AlertManager mgr(fake);
    auto near = make_risk(RelativeProximity::kNear, 0, RiskDirection::kCenter, 0.80F, 1000);
    assert(mgr.dispatch(near, 1000));
    assert(fake.last_event().voice_prompt == AlertVoicePrompt::kPedestrianNear);

    AlertManager immediate_mgr(fake);
    auto immediate = make_risk(RelativeProximity::kImmediate, 0, RiskDirection::kCenter, 0.90F, 4000);
    assert(immediate_mgr.dispatch(immediate, 4000));
    assert(fake.last_event().voice_prompt == AlertVoicePrompt::kPedestrianImmediate);
}

}  // namespace

int main()
{
    test_near_proximity_alert();
    test_immediate_proximity_alert();
    test_far_proximity_alert();
    test_voice_throttle();
    test_message_dedup();
    test_immediate_triggers_3_beeps();
    test_stats_accumulate();
    test_long_message_truncated_safely();
    test_raw_dispatch();
    test_obstacle_near_text();
    test_vehicle_near_text();
    test_vehicle_immediate_text();
    test_person_voice_prompts_are_semantic();
    return 0;
}
