#pragma once

// ─────────────────────────────────────────────────────────────
// vision_types.hpp — 全系统共享类型定义
//
// 所属模块：Vision AI V2 数据链路（协议解析 → 结果缓存 → 风险引擎）
// 职责：
//   - 定义 V2 协处理器检测结果的核心数据结构（VisionDetection / VisionResult）
//   - 定义链路健康状态（VisionHealth / VisionLinkState）
//   - 定义检测类别枚举（pedestrian / vehicle / obstacle）
//
// 本文件是「结果契约」的唯一权威来源。协议解析层、结果缓存层、
// 风险引擎、状态网页均依赖这里的类型，修改需全链路同步。
// ─────────────────────────────────────────────────────────────

#include <cstddef>
#include <cstdint>

namespace smart_glasses {

/// 单帧最多容纳的检测框数量。
/// 与 Grove V2 的 SSCMA 输出上限对齐；超过该数量的框会被解析/缓存层拒绝。
constexpr size_t kMaxVisionDetections = 16;

/// 检测目标类别（与模型训练时的类别索引一一对应，顺序不可变）。
enum VisionCategory : int {
    kPedestrian = 0,  // 行人
    kVehicle = 1,     // 车辆
    kObstacle = 2,    // 障碍物
};

/// 单个检测框（结构化表示，坐标处于 Grove V2 输出坐标系）。
struct VisionDetection {
    int category;    // 类别索引（见 VisionCategory）
    float score;     // 置信度，0.0 ~ 1.0（协议层已从 0~100 百分比换算为 0~1）
    int x;           // 框左上角 X（当前 V2 输出坐标系为 240×240）
    int y;           // 框左上角 Y
    int width;       // 框宽（像素）
    int height;      // 框高（像素）
};

/// 单次推理的耗时分解（各阶段毫秒数）。
struct VisionPerf {
    uint32_t preprocess_ms;   // 预处理（缩放/归一化）耗时
    uint32_t inference_ms;    // NPU 推理耗时
    uint32_t postprocess_ms;  // 后处理（NMS 等）耗时
    uint32_t transport_ms;    // 传输耗时（当前解析层未填充，保留为 0）
};

/// 一帧完整的检测结果（由 V2 的 INVOKE 事件解析而来）。
struct VisionResult {
    uint32_t sequence;      // 帧序号（单调递增，由缓存层维护）
    uint32_t timestamp_ms;  // 帧时间戳（由接收方打标，供帧龄/过期判断使用）
    VisionPerf perf;        // 推理性能数据
    size_t detection_count; // 有效检测框数量（≤ kMaxVisionDetections）
    VisionDetection detections[kMaxVisionDetections];  // 检测框数组
};

/// V2 链路状态机。
enum class VisionLinkState : uint8_t {
    kUnverified,  // 已初始化但尚未成功通信（或从未验证过）
    kOnline,      // 正常在线，最近一次轮询成功
    kDegraded,    // 曾在线但出现连续失败
    kOffline,     // 完全离线（传输层 begin 失败）
};

/// 链路健康快照（供状态网页 / 诊断面板只读展示）。
struct VisionHealth {
    VisionLinkState link_state;    // 当前链路状态
    bool model_ready;              // 模型是否已就绪（收到过有效推理结果）
    uint32_t last_success_ms;      // 最近一次成功轮询的毫秒时间戳
    uint32_t consecutive_failures; // 连续失败次数（用于判定 Degraded）
    uint32_t rejected_frames;      // 被缓存层拒绝的整帧数
    uint32_t rejected_detections;  // 被缓存层拒绝的单个检测框数
};

}  // namespace smart_glasses
