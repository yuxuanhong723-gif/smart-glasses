#pragma once

// ─────────────────────────────────────────────────────────────
// vision_result_cache.hpp — 线程安全检测结果缓存（声明）
//
// 所属模块：V2 数据链路第二环（协议解析之后，风险引擎之前）
// 职责：以「整帧替换」方式保存最新一帧检测结果，供多个读者
//       （视觉轮询任务、风险引擎、状态网页）安全读取快照。
//
// 设计要点：
//   - 单写多读：publish() 写入，latest()/计数查询读取
//   - 互斥锁保护（ESP_PLATFORM 用 FreeRTOS 信号量，主机测试用 std::mutex）
//   - 非法检测框被丢弃、非法整帧被拒绝，拒绝计数对外可观测
//   - 帧序号在发布时单调递增，供上层判断数据新旧
// ─────────────────────────────────────────────────────────────

#include <cstdint>

#include "vision_types.hpp"

#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#else
#include <mutex>
#endif

namespace smart_glasses {

/// 线程安全的最新帧缓存。
///
/// 单写多读模型：publish() 在锁内整体替换最新帧，读取方（latest()）
/// 拿到的是整帧的深拷贝快照，绝不会观察到半更新状态。
/// 拷贝构造/赋值被显式删除，因为内部持有不可复制的互斥锁。
class VisionResultCache {
public:
    /// 构造：创建并初始化互斥锁（ESP_PLATFORM 下失败会触发断言）。
    VisionResultCache();
    /// 析构：释放互斥锁（ESP_PLATFORM 下）。
    ~VisionResultCache();

    VisionResultCache(const VisionResultCache &) = delete;
    VisionResultCache &operator=(const VisionResultCache &) = delete;

    // Publishes a complete frame. Invalid individual detections are dropped;
    // malformed frames are rejected and never overwrite the previous snapshot.
    /// 发布一帧完整结果。
    /// 逐框校验：合法框保留，非法框丢弃并计入 rejected_detections；
    /// 若帧本身非法（框数越界等），整帧拒绝并计入 rejected_frames，
    /// 上一帧快照保持不变。
    ///
    /// 参数:
    ///   result       解析得到的检测结果（内部会被清洗）
    ///   timestamp_ms 接收方打标的时间戳（写入 result.timestamp_ms，
    ///                用于风险引擎的帧龄/过期判断）
    ///
    /// 返回值:
    ///   true  — 帧已接受，成为新的最新快照（序号 +1）
    ///   false — 整帧被拒绝，快照与序号均不变
    bool publish(const VisionResult &result, uint32_t timestamp_ms);

    /// 返回最新帧的深拷贝快照（锁内复制，读取后无锁安全问题）。
    VisionResult latest() const;

    /// 已被拒绝的整帧总数（诊断用，累计值）。
    uint32_t rejected_frame_count() const;

    /// 已被拒绝的单个检测框总数（诊断用，累计值）。
    uint32_t rejected_detection_count() const;

private:
    /// 单框合法性校验：类别在 [kPedestrian, kObstacle]、
    /// score 有限且在 [0.0, 1.0]、宽高为正、坐标非负。
    static bool is_valid_detection(const VisionDetection &detection);

    /// 加锁（ESP_PLATFORM 下阻塞等待信号量，可重入由调用方保证）。
    void lock() const;

    /// 解锁（ESP_PLATFORM 下释放信号量）。
    void unlock() const;

    VisionResult latest_{};        // 最新帧快照
    uint32_t rejected_frames_ = 0;      // 累计拒绝整帧数
    uint32_t rejected_detections_ = 0;  // 累计拒绝检测框数

#ifdef ESP_PLATFORM
    mutable SemaphoreHandle_t mutex_ = nullptr;  // FreeRTOS 互斥锁
#else
    mutable std::mutex mutex_;                  // 主机测试用的标准互斥锁
#endif
};

}  // namespace smart_glasses
