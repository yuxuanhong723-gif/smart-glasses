// ─────────────────────────────────────────────────────────────
// vision_v2_replay_transport.hpp — V2 回放传输层（声明）
//
// 所属模块：V2 数据链路驱动器 — 传输层
// 职责：从预录制的 SSCMA INVOKE JSON 事件序列中按时间顺序回放，
//       用于主机侧完整管线测试（test_v2_replay_full_pipeline）与
//       到货前的闭环验证。
//
// 特性：不依赖任何硬件 — 纯 C++ 实现，MinGW 与 ESP-IDF 均可编译。
//       支持 loop=true 循环回放，便于模拟持续工作的 V2。
// ─────────────────────────────────────────────────────────────

#pragma once

#include <cstddef>
#include <cstdint>

#include "vision_v2_transport.hpp"

namespace smart_glasses {

/// SSCMA JSON 回放传输层。
///
/// 从预录制的 SSCMA INVOKE JSON 事件序列中按时间顺序回放，
/// 用于主机侧完整管线测试和到货前闭环验证。
///
/// 不依赖任何硬件 — 纯 C++ 实现，MinGW 和 ESP-IDF 均可编译。
class VisionV2ReplayTransport : public VisionV2Transport {
public:
    /// @param events  SSCMA INVOKE JSON 字符串数组（调用者持有生命周期）
    /// @param count   事件数量
    /// @param loop    播完后是否循环（true 则回到第一帧继续）
    explicit VisionV2ReplayTransport(const char *const events[],
                                      size_t count,
                                      bool loop = false);

    /// 装载回放数据并复位游标。events 为空或 count 为 0 时返回 false。
    bool begin() override;
    /// 模拟 INVOKE：只要已装载且未耗尽即视为成功。
    bool request_invoke() override;
    /// 逐帧返回下一个事件（不含超时语义，timeout_ms 被忽略）。
    /// @return 事件字节数；未装载/已耗尽/缓冲不足返回 -1
    int read_event(char *buffer, size_t capacity, uint32_t timeout_ms) override;

    /// 复位回放状态（游标归零、清空耗尽标记），下次需重新 begin()。
    void reset();
    /// 当前将要回放的帧索引（已读取帧数）。
    size_t current_index() const { return index_; }
    /// 总事件数量。
    size_t total_events() const { return event_count_; }
    /// 是否已耗尽（loop=false 且播完最后一条）。
    bool exhausted() const { return exhausted_; }

private:
    const char *const *events_;  // 事件数组指针（调用者持有）
    size_t event_count_;         // 事件总数
    bool loop_;                  // 是否循环回放
    size_t index_ = 0;           // 下一帧游标
    bool exhausted_ = false;     // 非循环模式下是否已播完
    bool begun_ = false;         // begin() 是否已成功
};

}  // namespace smart_glasses
