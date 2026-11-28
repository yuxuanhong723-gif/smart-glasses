// ─────────────────────────────────────────────────────────────
// vision_ai_v2_service.cpp — 后台视觉服务（实现）
//
// 轮询协议（SSCMA AT 指令握手）：
//   request_invoke() 发出 INVOKE 命令后，传输层依次返回两帧——
//   1) type=0 的命令响应帧（确认已收到命令）
//   2) type=1 的推理事件帧（携带检测结果 JSON）
// 两帧必须以固定顺序消费，poll_once() 用 kMaxInvokeFrames 上限做兜底，
// 防止一帧缺失时无限等待。
// ─────────────────────────────────────────────────────────────

#include "vision_ai_v2_service.hpp"

#include <cstring>

#include "vision_v2_protocol.hpp"

namespace smart_glasses {
namespace {

constexpr size_t kEventBufferSize = 1024;  // 单帧事件缓冲（字节），足够容纳 INVOKE JSON
constexpr uint32_t kEventTimeoutMs = 1000; // 单帧读取超时（毫秒）
// SSCMA emits a type=0 response confirming INVOKE, then a type=1 event
// containing the model result.  Both frames must be consumed in that order.
// SSCMA 先回 type=0 的命令确认帧，再回 type=1 的结果事件帧；
// 两帧必须按序消费，故每轮最多读取 2 帧。
constexpr int kMaxInvokeFrames = 2;

/// 判断一帧是否为携带推理结果的 INVOKE 事件。
/// type 字段需为 1（兼容有无空格两种写法），且文本含 "INVOKE"。
bool is_v2_invoke_event(const char *frame)
{
    if (frame == nullptr) return false;
    // SSCMA 输出 "type": 1 或 "type":1 两种格式，均需识别
    const bool event_type = std::strstr(frame, "\"type\": 1") != nullptr ||
                            std::strstr(frame, "\"type\":1") != nullptr;
    return event_type && std::strstr(frame, "INVOKE") != nullptr;
}

}  // namespace

/// 构造：仅保存传输层引用，不初始化任何资源（真正的初始化在 init()）。
VisionAiV2Service::VisionAiV2Service(VisionV2Transport &transport) : transport_(transport) {}

bool VisionAiV2Service::init()
{
    // 传输层 begin() 失败（如无硬件）→ 链路直接置为 kOffline
    initialized_ = transport_.begin();
    if (!initialized_) {
        health_.link_state = VisionLinkState::kOffline;
        health_.model_ready = false;
        return false;
    }

    // 已接通但尚未验证 → kUnverified，等待第一轮成功轮询
    health_.link_state = VisionLinkState::kUnverified;
    health_.model_ready = false;
    health_.consecutive_failures = 0;
    return true;
}

bool VisionAiV2Service::poll_once(uint32_t now_ms)
{
    // 未初始化（init 失败或从未调用）直接返回失败
    if (!initialized_) {
        return false;
    }
    // 下发 INVOKE 请求；发送失败即记为一次失败
    if (!transport_.request_invoke()) {
        record_failure();
        return false;
    }

    char event[kEventBufferSize]{};
    int length = -1;
    // 循环最多消费 kMaxInvokeFrames 帧：跳过 type=0 命令响应，直到拿到 type=1 事件
    for (int frame = 0; frame < kMaxInvokeFrames; ++frame) {
        length = transport_.read_event(event, sizeof(event), kEventTimeoutMs);
        // 读取失败/超时，或缓冲被填满（可能截断 JSON）→ 记为失败
        if (length <= 0 || static_cast<size_t>(length) >= sizeof(event)) {
            record_failure();
            return false;
        }
        // 命中 type=1 的 INVOKE 事件，跳出循环开始解析
        if (is_v2_invoke_event(event)) break;
        // 这一帧是 type=0 命令响应，置为「未消费到事件」并读取下一帧
        length = -1;  // Type=0 command response; consume it before the event.
    }
    // 两帧内都没拿到事件 → 握手未完成，记为失败
    if (length <= 0) {
        record_failure();
        return false;
    }

    // 解析 JSON 并发布到缓存；任一步失败都算本次轮询失败
    VisionResult result{};
    if (!parse_v2_invoke_event(event, static_cast<size_t>(length), &result)
        || !result_cache_.publish(result, now_ms)) {
        record_failure();
        return false;
    }

    // 整条链路成功：置在线、模型就绪、记录成功时间、清零连续失败
    health_.link_state = VisionLinkState::kOnline;
    health_.model_ready = true;
    health_.last_success_ms = now_ms;
    health_.consecutive_failures = 0;
    return true;
}

VisionResult VisionAiV2Service::latest_result() const
{
    // 透传结果缓存的深拷贝快照
    return result_cache_.latest();
}

VisionHealth VisionAiV2Service::health() const
{
    // 合并自身健康状态与缓存层的拒绝统计，返回一个一致快照
    VisionHealth snapshot = health_;
    snapshot.rejected_frames = result_cache_.rejected_frame_count();
    snapshot.rejected_detections = result_cache_.rejected_detection_count();
    return snapshot;
}

void VisionAiV2Service::record_failure()
{
    // 连续失败计数 +1；只要出现过失败就把链路降级为 kDegraded
    // （首次成功轮询后才会回到 kOnline）
    ++health_.consecutive_failures;
    health_.link_state = VisionLinkState::kDegraded;
}

}  // namespace smart_glasses
