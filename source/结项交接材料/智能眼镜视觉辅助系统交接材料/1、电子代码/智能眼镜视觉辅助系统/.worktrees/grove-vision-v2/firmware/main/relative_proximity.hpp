#pragma once

// ─────────────────────────────────────────────────────────────
// relative_proximity.hpp — 视觉相对接近估计器
//
// 所属模块：RiskEngine 风险引擎（相对接近估计子模块）
// 职责：
//   - 基于检测框面积与底部位置估算目标相对用户的「接近等级」
//   - 输出非米级、仅相对量的接近评分（score ∈ [0,1]）
//   - 维护「类别×方向」轨道，提供稳定帧判定与滞回降级
//
// 本估计器替代早期「面积阈值直判」方案：改用类别专属阈值
// （pedestrian/vehicle/obstacle 各两组）适配不同目标尺寸，
// 降低行人小框误报、车辆大框虚警。
// ─────────────────────────────────────────────────────────────

#include <cstdint>

#include "risk_types.hpp"
#include "vision_types.hpp"

namespace smart_glasses {

/// 单次接近观测结果（每次对检测框调用 observe 产生）。
struct ProximityObservation {
    RelativeProximity level;    // 本次生效的接近等级（含稳定帧压制后的有效等级）
    float score;                // 原始接近评分 [0,1]，越高越近
    uint8_t stable_frames;      // 当前等级已连续出现的帧数
    bool stable;                // 稳定帧数是否达标（false 时等级被压制为 kFar）
    bool valid;                 // 观测是否有效（置信度/尺寸/类别不合法时为 false）
};

/// 接近估计器可调参数。
/// 阈值数组下标即类别索引（0=pedestrian, 1=vehicle, 2=obstacle）。
struct RelativeProximityConfig {
    float min_confidence = 0.50F;        // 低于此置信度的检测不参与接近估计
    uint8_t stable_frames_required = 3;  // 达到该连续帧数才算稳定（跨帧防抖）
    uint32_t stale_reset_ms = 750;       // 轨道超过该时长未更新则重置为 kFar
    float downgrade_hysteresis = 0.08F;  // 降级滞回带（防止阈值附近来回跳变）
    float near_threshold[3] = {0.44F, 0.38F, 0.46F};      // 进入 kNear 的类别专属评分阈值
    float immediate_threshold[3] = {0.72F, 0.66F, 0.74F}; // 进入 kImmediate 的类别专属评分阈值
    uint32_t frame_width = 240;   // V2 输出坐标系宽度（用于面积/位置归一化）
    uint32_t frame_height = 240;  // V2 输出坐标系高度
};

/// 视觉相对接近估计器。
///
/// 职责：
/// - 每次调用 observe 对单个检测框计算接近评分并判定等级
/// - 按「类别×方向」维护 9 条轨道（tracks_），跨帧累积稳定帧计数
/// - 稳定帧不足时压制升级（仍报 kFar），达标后才上报真实等级，抑制单帧抖动
/// - 等级下降时使用滞回带，避免在阈值附近来回跳变
///
/// 注意：所有接近等级仅基于框面积 + 底部位置，**不代表真实米级距离**。
class RelativeProximityEstimator {
public:
    /// config: 估计器参数（类别专属阈值、稳定帧数、滞回带等），默认使用内置推荐值
    explicit RelativeProximityEstimator(
        const RelativeProximityConfig &config = RelativeProximityConfig{});

    /// 对单个检测框做一次接近观测。
    /// det: V2 输出的单个检测框；now_ms: 当前毫秒时间戳（用于过期重置）。
    /// 返回观测结果；不合法输入（低置信度/非法尺寸/非法类别）返回 valid=false。
    ProximityObservation observe(const VisionDetection &det, uint32_t now_ms);

    /// 清空全部 9 条轨道的状态（回到 kFar）。测试与链路重置时使用。
    void reset();

private:
    /// 单条「类别×方向」轨道的跨帧状态。
    struct TrackState {
        RelativeProximity level = RelativeProximity::kFar; // 当前等级
        float score = 0.0F;                               // 最近一次评分
        uint8_t stable_frames = 0;                        // 当前等级已稳定的连续帧数
        uint32_t last_update_ms = 0;                      // 最近更新时间（过期判断）
    };

    float compute_score(const VisionDetection &det) const; // 面积+底部位置 → [0,1] 评分
    static RiskDirection compute_direction(int box_center_x, uint32_t frame_w); // 中心X → 左/中/右
    static size_t track_index(int category, RiskDirection dir); // 类别×方向 → 轨道下标 0-8
    RelativeProximity classify(float score, int category,
                               const TrackState &prev) const; // 评分+滞回 → 目标等级

    RelativeProximityConfig config_;
    TrackState tracks_[9];  // 3 类别 × 3 方向 = 9 条独立轨道
};

}  // namespace smart_glasses
