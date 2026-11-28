// ─────────────────────────────────────────────────────────────
// vision_v2_transport.hpp — V2 传输层抽象接口（声明）
//
// 所属模块：V2 数据链路驱动器 — 传输层
// 职责：定义 Grove Vision AI V2 协处理器通信的最小统一契约，
//       让上层业务（VisionAiV2Service）与具体物理链路完全解耦。
//
// 传输层只搬运 SSCMA 命令响应/事件帧，不暴露摄像头帧，
// 也不去猜测未文档化的 I2C 线格式——这是有意为之的设计边界。
//
// 四种实现：
//   VisionV2UartTransport       实机 UART 传输（当前主用后端）
//   VisionV2I2cTransport        I2C 传输（骨架，到货后启用）
//   VisionV2ReplayTransport     测试回放（无硬件，纯 C++）
//   VisionV2UnverifiedTransport 无硬件占位（始终失败，安全降级）
// ─────────────────────────────────────────────────────────────

#pragma once

#include <cstddef>
#include <cstdint>

namespace smart_glasses {

/// V2 传输层抽象接口 — 所有物理/逻辑传输的统一契约。
///
/// 生命周期约定：begin() 初始化底层链路 → request_invoke() 触发推理 →
/// read_event() 读取事件帧 → 对象析构时释放资源。
// Transport only moves SSCMA command responses/events. It intentionally does
// not expose camera frames or infer an undocumented I2C wire format.
class VisionV2Transport {
public:
    /// 虚析构 — 保证派生传输类在删除时正确释放底层资源。
    virtual ~VisionV2Transport() = default;

    /// 初始化底层传输链路（打开 UART / 建立 I2C / 装载回放数据等）。
    /// @return true  初始化成功，可开始收发
    /// @return false 初始化失败（如无硬件），上层将链路置为 kOffline
    virtual bool begin() = 0;

    /// 向 V2 下发一次推理请求（SSCMA "AT+INVOKE=1,0,1\r\n"）。
    /// @return true  命令已发出
    /// @return false 命令发送失败，上层记为一次轮询失败
    virtual bool request_invoke() = 0;

    /// 读取一帧事件数据到 buffer（末尾补 '\0'）。
    /// @param buffer     输出缓冲区（由调用者提供，容量须 ≥ capacity）
    /// @param capacity   缓冲区容量（字节）
    /// @param timeout_ms 单帧读取超时（毫秒）
    /// @return 读取到的有效字节数（不含结尾 '\0'）；失败或超时返回 -1
    virtual int read_event(char *buffer, size_t capacity, uint32_t timeout_ms) = 0;
};

}  // namespace smart_glasses
