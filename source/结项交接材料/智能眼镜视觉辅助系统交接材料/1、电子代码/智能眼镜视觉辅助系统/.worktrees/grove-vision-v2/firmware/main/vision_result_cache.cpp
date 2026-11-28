// ─────────────────────────────────────────────────────────────
// vision_result_cache.cpp — 线程安全检测结果缓存（实现）
//
// 实现要点：
//   - 锁抽象：ESP_PLATFORM（固件）用 FreeRTOS 互斥信号量，
//     否则（主机端 C++ 单元测试）用 std::mutex，两套实现并存。
//   - publish() 分两个阶段：先在无锁区完成逐框清洗（CPU 密集的
//     is_valid_detection 校验），再在锁内完成整体替换，尽量缩短持锁时间。
//   - 序号 sequence 基于旧帧 +1，保证单调递增。
// ─────────────────────────────────────────────────────────────

#include "vision_result_cache.hpp"

#include <cmath>

#ifdef ESP_PLATFORM
#include "esp_assert.h"
#endif

namespace smart_glasses {

VisionResultCache::VisionResultCache()
{
#ifdef ESP_PLATFORM
    // 创建 FreeRTOS 互斥锁；失败即断言，缓存无法在无锁下安全工作
    mutex_ = xSemaphoreCreateMutex();
    configASSERT(mutex_ != nullptr);
#endif
}

VisionResultCache::~VisionResultCache()
{
#ifdef ESP_PLATFORM
    if (mutex_ != nullptr) {
        vSemaphoreDelete(mutex_);
        mutex_ = nullptr;
    }
#endif
}

bool VisionResultCache::publish(const VisionResult &result, uint32_t timestamp_ms)
{
    // 帧级合法性预检：检测框数量越界即整帧拒绝，拒绝计数在锁内累加
    if (result.detection_count > kMaxVisionDetections) {
        lock();
        ++rejected_frames_;
        unlock();
        return false;
    }

    // 阶段一（无锁）：构造清洗后的新帧。
    // 只保留合法框，非法框逐个丢弃并累计数量，待阶段二并入统计。
    VisionResult sanitized{};
    sanitized.timestamp_ms = timestamp_ms;
    sanitized.perf = result.perf;
    uint32_t rejected_detections = 0;
    for (size_t i = 0; i < result.detection_count; ++i) {
        if (is_valid_detection(result.detections[i])) {
            sanitized.detections[sanitized.detection_count++] = result.detections[i];
        } else {
            ++rejected_detections;
        }
    }

    // 阶段二（锁内）：整体替换最新帧，序号单调递增，合并拒绝统计
    lock();
    sanitized.sequence = latest_.sequence + 1;
    latest_ = sanitized;
    rejected_detections_ += rejected_detections;
    unlock();
    return true;
}

VisionResult VisionResultCache::latest() const
{
    // 锁内拷贝整帧，解锁后返回的是与内部状态无关的深拷贝
    lock();
    const VisionResult snapshot = latest_;
    unlock();
    return snapshot;
}

uint32_t VisionResultCache::rejected_frame_count() const
{
    lock();
    const uint32_t value = rejected_frames_;
    unlock();
    return value;
}

uint32_t VisionResultCache::rejected_detection_count() const
{
    lock();
    const uint32_t value = rejected_detections_;
    unlock();
    return value;
}

/// 单框合法性校验：类别必须在合法枚举范围内，
/// 置信度必须有限且落在 [0.0, 1.0]，宽高必须为正，坐标必须非负。
/// 通过校验的数据才能进入缓存，防止脏数据污染下游风险判断。
bool VisionResultCache::is_valid_detection(const VisionDetection &detection)
{
    return detection.category >= kPedestrian && detection.category <= kObstacle
           && std::isfinite(detection.score) && detection.score >= 0.0F
           && detection.score <= 1.0F && detection.width > 0 && detection.height > 0
           && detection.x >= 0 && detection.y >= 0;
}

void VisionResultCache::lock() const
{
#ifdef ESP_PLATFORM
    // 无限期等待互斥锁；publish/latest 的持锁区间都很短，不会死锁
    xSemaphoreTake(mutex_, portMAX_DELAY);
#else
    mutex_.lock();
#endif
}

void VisionResultCache::unlock() const
{
#ifdef ESP_PLATFORM
    xSemaphoreGive(mutex_);
#else
    mutex_.unlock();
#endif
}

}  // namespace smart_glasses
