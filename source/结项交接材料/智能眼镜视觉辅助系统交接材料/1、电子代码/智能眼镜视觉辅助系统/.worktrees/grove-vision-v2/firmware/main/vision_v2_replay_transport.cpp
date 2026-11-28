// ─────────────────────────────────────────────────────────────
// vision_v2_replay_transport.cpp — V2 回放传输层（实现）
//
// 所属模块：V2 数据链路驱动器 — 传输层
// 职责：实现 VisionV2ReplayTransport——按序回放预录制事件，
//       模拟 Grove Vision AI V2 的 SSCMA INVOKE 输出。
//       全部为纯内存操作，无硬件、无阻塞等待。
// ─────────────────────────────────────────────────────────────

#include "vision_v2_replay_transport.hpp"

#include <cstring>

namespace smart_glasses {

/// 构造：保存事件数组指针、数量与循环标志（生命周期由调用者保证）。
VisionV2ReplayTransport::VisionV2ReplayTransport(
    const char *const events[], size_t count, bool loop)
    : events_(events), event_count_(count), loop_(loop) {}

/// 装载回放数据。事件数组为空或没有事件则拒绝启动。
bool VisionV2ReplayTransport::begin()
{
    if (events_ == nullptr || event_count_ == 0) {
        return false;
    }
    begun_ = true;
    index_ = 0;        // 游标回到第一帧
    exhausted_ = false;  // 清除耗尽标记
    return true;
}

/// 模拟 INVOKE 请求：只要已装载且未耗尽，就认为命令发送成功。
bool VisionV2ReplayTransport::request_invoke()
{
    if (!begun_) return false;
    if (exhausted_) return false;
    return true;
}

/// 返回下一个事件帧。timeout_ms 无意义（无 I/O 等待），忽略。
/// 非循环模式下播完最后一帧后置 exhausted_ 并返回 -1。
int VisionV2ReplayTransport::read_event(char *buffer, size_t capacity,
                                         uint32_t /*timeout_ms*/)
{
    if (!begun_ || exhausted_ || events_ == nullptr ||
        buffer == nullptr || capacity == 0) {
        return -1;
    }

    // 越界处理：非循环 → 置耗尽并返回 -1；循环 → 回到第一帧
    if (index_ >= event_count_) {
        if (loop_) {
            index_ = 0;
        } else {
            exhausted_ = true;
            return -1;
        }
    }

    const size_t length = std::strlen(events_[index_]);
    if (length >= capacity) {
        exhausted_ = true;  // 目标缓冲放不下当前事件 → 视为不可恢复
        return -1;
    }

    // 拷贝事件并追加 '\0'，游标前进
    std::memcpy(buffer, events_[index_], length);
    buffer[length] = '\0';
    ++index_;
    return static_cast<int>(length);
}

/// 复位：游标归零、清除耗尽标记，并回到「未装载」状态（需重新 begin()）。
void VisionV2ReplayTransport::reset()
{
    index_ = 0;
    exhausted_ = false;
    begun_ = false;
}

}  // namespace smart_glasses
