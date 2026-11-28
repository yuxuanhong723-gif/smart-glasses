#include "risk_engine.hpp"

RiskLevel RiskEngine::classify_distance(float distance_m) {
    if (distance_m < 1.0F) {
        return RiskLevel::High;
    }
    if (distance_m < 2.0F) {
        return RiskLevel::Medium;
    }
    if (distance_m < 3.0F) {
        return RiskLevel::Low;
    }
    return RiskLevel::None;
}

bool RiskEngine::is_in_forward_risk_zone(const DetectionResult& detection) {
    // center_x 在 0.25–0.75：目标在相机画面中部 50% 的行走风险区。
    return detection.center_x >= kRiskZoneLeft && detection.center_x <= kRiskZoneRight;
}

RiskDecision RiskEngine::update(const DetectionResult& detection, int64_t now_ms) {
    const bool confirmed =
        detection.confidence >= kConfidenceThreshold && is_in_forward_risk_zone(detection);

    if (!confirmed) {
        consecutive_confirmed_frames_ = 0;
        previous_level_ = RiskLevel::None;
        return {};
    }

    ++consecutive_confirmed_frames_;
    const RiskLevel current_level = classify_distance(detection.approximate_distance_m);
    if (current_level == RiskLevel::None ||
        consecutive_confirmed_frames_ < kRequiredConsecutiveFrames) {
        return {current_level, false};
    }

    const bool escalated = static_cast<int>(current_level) > static_cast<int>(previous_level_);
    const bool cooldown_finished = (now_ms - last_alert_ms_) >= kCooldownMs;
    const bool should_alert = escalated || cooldown_finished;

    if (should_alert) {
        last_alert_ms_ = now_ms;
    }
    previous_level_ = current_level;
    return {current_level, should_alert};
}
