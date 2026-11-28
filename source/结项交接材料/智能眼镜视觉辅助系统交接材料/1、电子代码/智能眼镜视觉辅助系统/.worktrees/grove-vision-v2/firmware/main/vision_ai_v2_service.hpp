#pragma once

// ─────────────────────────────────────────────────────────────
// vision_ai_v2_service.hpp — 后台视觉服务（声明）
//
// 所属模块：V2 数据链路驱动器（传输层之上，业务主控 main.cpp 之下）
// 职责：把「一次 V2 轮询」封装为可重入的 poll_once 调用：
//       请求推理 → 读取事件帧 → 解析 JSON → 写入缓存 → 更新健康状态。
// 由 main.cpp 的 vision_poll_task 每 250ms 调用一次，不持有自有线程。
// ─────────────────────────────────────────────────────────────

#include <cstdint>

#include "vision_result_cache.hpp"
#include "vision_v2_transport.hpp"

namespace smart_glasses {

/// 后台视觉服务 — 驱动一次完整的「V2 → 协议 → 缓存」数据链路。
///
/// 对外只暴露三种操作：init() 初始化传输层、
/// poll_once() 执行一轮轮询、latest_result()/health() 查询结果与健康度。
/// 内部组合 VisionV2Transport（传输抽象）与 VisionResultCache（结果缓存）。
class VisionAiV2Service {
public:
    /// transport: 底层传输实现（UART 骨架 / 无硬件占位），持引用不转移所有权
    explicit VisionAiV2Service(VisionV2Transport &transport);

    /// 初始化传输层（begin）。失败则链路置为 kOffline 并返回 false。
    bool init();

    /// 执行一轮轮询（请求 + 读取 + 解析 + 发布）。
    /// now_ms 为当前毫秒时间戳，用于打标与超时判定。
    /// 成功返回 true 并更新链路为 kOnline；任何环节失败返回 false，
    /// 内部累计 consecutive_failures 并把链路置为 kDegraded。
    bool poll_once(uint32_t now_ms);

    /// 返回最新检测结果快照（透传结果缓存，无锁后深拷贝）。
    VisionResult latest_result() const;

    /// 返回链路健康快照（含缓存层拒绝统计的合并视图）。
    VisionHealth health() const;

private:
    /// 记录一次失败：连续失败计数 +1，链路降级为 kDegraded。
    void record_failure();

    VisionV2Transport &transport_;       // 底层传输抽象（注入，非拥有）
    VisionResultCache result_cache_;     // 线程安全最新帧缓存
    VisionHealth health_{VisionLinkState::kUnverified, false, 0, 0, 0, 0};  // 链路健康状态
    bool initialized_ = false;           // init() 是否已成功
};

}  // namespace smart_glasses
