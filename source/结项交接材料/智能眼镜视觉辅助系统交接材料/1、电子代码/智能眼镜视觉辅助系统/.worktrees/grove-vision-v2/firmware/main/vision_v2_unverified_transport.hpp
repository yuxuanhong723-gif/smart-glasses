// ─────────────────────────────────────────────────────────────
// vision_v2_unverified_transport.hpp — 无硬件占位传输层（声明）
//
// 所属模块：V2 数据链路驱动器 — 传输层
// 职责：Grove Vision AI V2 硬件未到货/未验证前的默认后端。
//       三个操作无条件失败，保证固件明确处于 offline/unverified
//       状态，绝不产生虚假检测结果或过期播报。
//
// 到货替换指引：基于实机日志改用 vision_v2_i2c_transport
//   或 vision_v2_uart_transport，见类内文档的验证步骤。
// ─────────────────────────────────────────────────────────────

#pragma once

#include "vision_v2_transport.hpp"

namespace smart_glasses {

/// 默认后端 — Grove Vision AI V2 硬件未到货前始终失败。
///
/// 三个操作必须失败，确保固件明确处于 offline/unverified 状态，
/// 不会产生虚假检测结果或过期播报。
///
/// V2 到货后，需基于实机日志替换为 vision_v2_i2c_transport
/// 或 vision_v2_uart_transport。更换前请：
/// 1. 用 SenseCraft 验证 OV5647 彩色画面和坐标方向
/// 2. 确认 I2C 地址 0x62 或 UART 接线
/// 3. 确保连续 100 次通讯成功率 ≥ 100%
/// 4. 保存模型 SHA-256、100 次 P50/P95 延迟和接线记录
class VisionV2UnverifiedTransport final : public VisionV2Transport {
public:
    /// 无硬件 → 初始化恒失败（上层据此置链路为 kOffline）。
    bool begin() override { return false; }
    /// 无硬件 → INVOKE 恒失败。
    bool request_invoke() override { return false; }
    /// 无硬件 → 读取恒失败（返回 -1）。
    int read_event(char *, size_t, uint32_t) override { return -1; }
};

}  // namespace smart_glasses
