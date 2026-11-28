#pragma once

#include <cstdint>

enum class ObjectClass : uint8_t {
    Person,
    Obstacle,
    Unknown,
};

enum class RiskLevel : uint8_t {
    None,
    Low,
    Medium,
    High,
};

// 这是模型输出转换后的统一格式。坐标范围为 0.0 到 1.0。
struct DetectionResult {
    ObjectClass object_class = ObjectClass::Unknown;
    float confidence = 0.0F;
    float center_x = 0.5F;
    float box_width = 0.0F;
    float approximate_distance_m = 99.0F;  // 单目估计，仅用于学习示例
};

struct RiskDecision {
    RiskLevel level = RiskLevel::None;
    bool should_alert = false;
};

class RiskEngine {
public:
    RiskDecision update(const DetectionResult& detection, int64_t now_ms);

private:
    static constexpr float kConfidenceThreshold = 0.60F;
    static constexpr float kRiskZoneLeft = 0.25F;
    static constexpr float kRiskZoneRight = 0.75F;
    static constexpr int kRequiredConsecutiveFrames = 2;
    static constexpr int64_t kCooldownMs = 2000;

    int consecutive_confirmed_frames_ = 0;
    RiskLevel previous_level_ = RiskLevel::None;
    int64_t last_alert_ms_ = -kCooldownMs;

    static RiskLevel classify_distance(float approximate_distance_m);
    static bool is_in_forward_risk_zone(const DetectionResult& detection);
};
