#pragma once

// ─────────────────────────────────────────────────────────────
// alert_manager.hpp — 提示管理器
//
// 所属模块：AlertManager 提示调度（alert_manager → alert_types）
// 系统职责：
//   - 接收 RiskEngine 产出的 RiskEvent，转为 AlertEvent 后下发
//   - 优先级映射：kCritical→kCritical, kWarning→kHigh, kInfo→kNormal
//   - 节流：语音 ≥2500ms 间隔、蜂鸣 ≥1000ms 间隔
//   - 去重：相同 message 文本在 3000ms 窗口内只下发一次
//   - 非阻塞：dispatch 立即返回，不等待硬件 ACK
//
// 位于数据链路末端：上游 RiskEngine，下游 AlertOutput（SYN6288/蜂鸣器）。
// 本模块只调度不驱动外设，输出端由外部注入。
// ─────────────────────────────────────────────────────────────

#include <cstdint>

#include "alert_types.hpp"
#include "risk_types.hpp"

namespace smart_glasses {

/// 提示管理器配置（节流/去重/队列参数）。
struct AlertManagerConfig {
    uint32_t voice_min_interval_ms = 2500;   // 两次语音间最小间隔（节流）
    uint32_t buzzer_min_interval_ms = 1000;   // 蜂鸣器最小间隔
    uint32_t dedup_window_ms = 3000;          // 相同消息文本在窗口内去重
    uint32_t max_queue_size = 16;             // 事件队列上限
};

/// 提示管理器。
///
/// 职责：
/// - 接收 RiskEvent 并转换为 AlertEvent
/// - 优先级调度：Critical > High > Normal > Low
/// - 节流：同一通道在 min_interval 内不发第二次
/// - 去重：相同 message 文本在 dedup_window 内只发一次
/// - 不阻塞：emit 调用立即返回，不等待硬件 ACK
///
/// 本模块只管理事件调度，不绑定任何 GPIO/UART 外设。
class AlertManager {
public:
    explicit AlertManager(AlertOutput &output,
                          const AlertManagerConfig &config = AlertManagerConfig{});

    /// 从 RiskEvent 生成提示并尝试输出。
    /// 返回 true 表示事件已成功派发到 output。
    bool dispatch(const RiskEvent &risk, uint32_t now_ms);

    /// 直接下发原始 AlertEvent（测试/手动用）。
    bool dispatch_raw(const AlertEvent &event, uint32_t now_ms);

    /// 查询状态。
    uint32_t dispatched_count() const { return dispatched_; }
    uint32_t throttled_count() const { return throttled_; }
    uint32_t dropped_count() const { return dropped_; }

    void reset_stats();

private:
    /// RiskLevel → AlertPriority 映射。
    /// kCritical→kCritical, kWarning→kHigh, kInfo→kNormal, 其余→kLow。
    static AlertPriority map_priority(RiskLevel level);

    /// RiskEvent 展开为 AlertEvent（语音文本 + 蜂鸣次数）。
    /// 类别×接近等级拼接固定短句；通道当前统一为 kVoice。
    static AlertEvent build_alert(const RiskEvent &risk);

    /// 节流检查：同通道在 min_interval 内不发第二次；通过则更新最近时间戳。
    bool check_throttle(AlertChannel channel, uint32_t now_ms);
    /// 去重检查：message 文本在 dedup_window 内已发过则拒绝；通过则写入去重环。
    bool check_dedup(const char *message, uint32_t now_ms);

    AlertOutput &output_;       // 注入的输出端引用（语音/蜂鸣器实现）
    AlertManagerConfig config_; // 节流/去重/队列参数

    // 节流跟踪（记录各通道最近一次放行的毫秒时间戳）
    uint32_t last_voice_ms_ = 0;
    uint32_t last_buzzer_ms_ = 0;

    // 去重历史（环形缓冲区，容量 8）
    struct DedupEntry {
        char message[80];       // 最近下发的消息文本
        uint32_t timestamp_ms;  // 下发时刻（用于窗口判断）
    };
    DedupEntry dedup_ring_[8]{};
    uint8_t dedup_write_ = 0;  // 环形缓冲写入游标（0-7 循环）

    // 统计（供状态页/诊断查询）
    uint32_t dispatched_ = 0;  // 实际下发的提示数
    uint32_t throttled_ = 0;   // 被节流拦截的次数
    uint32_t dropped_ = 0;     // 被去重拦截的次数
};

}  // namespace smart_glasses
