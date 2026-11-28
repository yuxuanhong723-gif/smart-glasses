// ─────────────────────────────────────────────────────────────
// vision_v2_i2c_transport.hpp — V2 I2C 传输层（声明）
//
// 所属模块：V2 数据链路驱动器 — 传输层
// 职责：通过 I2C 总线与 Grove Vision AI V2 通信（SSCMA 协议）。
//
// 状态：骨架实现 — 文件参与固件编译，但真实 I2C 初始化被
//   Kconfig 开关 CONFIG_V2_HARDWARE_VERIFIED 门控：
//   - n（当前默认）：begin() 恒返回 false，走无硬件占位降级
//   - y（到货并验证电平后）：执行真实 I2C 初始化与 SSCMA 收发
//
// 另注：当前实机主用后端是 UART（vision_v2_uart_transport），
//   I2C 作为到货后的备选链路保留。
// ─────────────────────────────────────────────────────────────

#pragma once

#include <cstddef>
#include <cstdint>

#include "vision_v2_transport.hpp"

namespace smart_glasses {

/// Grove Vision AI V2 — I2C 真实传输实现。
///
/// 协议依据:  Seeed SSCMA_MICRO 库 (MIT 协议)
///   https://github.com/Seeed-Studio/Seeed_Arduino_SSCMA
///   Seeed_Arduino_SSCMA 仓库内的 SSCMA_MICRO 子模块
///
/// I2C 写格式 (触发 INVOKE):
///   [target_id(1B) | len_L(1B) | len_H(1B)] + cmd_bytes
///   其中 target_id = 0x00 (默认模型槽), cmd_bytes = "AT+INVOKE=1,0,1\r\n"
///
/// I2C 读格式 (获取结果):
///   先读 2 字节获得可用长度 (LE uint16): available = buf[0] | (buf[1] << 8)
///   若 available > 0, 再读 available 字节即为 SSCMA JSON 事件
///
/// 硬件安全:
///   - V2_HARDWARE_VERIFIED=n 时 init() 始终返回 false (硬件保护)
///   - 到货后必须先测量 I2C 总线高电平 (SDA/SCL 对 GND), 确认为 3.3V
///   - 若总线被上拉到 5V, 必须使用双向 I2C 电平转换器 (如 PCA9306/TXS0102)
///   - 禁止在未测量电平的情况下直接连接 XIAO 与 V2 的 I2C 引脚
///
/// 引脚: GPIO5(SDA/D4), GPIO6(SCL/D5) — 对应 XIAO Grove I2C 端口
class VisionV2I2cTransport : public VisionV2Transport {
public:
    /// @param sda_pin     SDA GPIO (默认 GPIO5/D4)
    /// @param scl_pin     SCL GPIO (默认 GPIO6/D5)
    /// @param dev_addr    7-bit I2C 地址 (默认 0x62)
    /// @param freq_hz     I2C 总线频率 (默认 100000)
    explicit VisionV2I2cTransport(int sda_pin = 5, int scl_pin = 6,
                                   uint8_t dev_addr = 0x62,
                                   uint32_t freq_hz = 100000);

    ~VisionV2I2cTransport() override;

    bool begin() override;
    bool request_invoke() override;
    int read_event(char *buffer, size_t capacity, uint32_t timeout_ms) override;

private:
    int sda_pin_;
    int scl_pin_;
    uint8_t dev_addr_;
    uint32_t freq_hz_;
    void *i2c_bus_handle_;  // opaque: i2c_master_bus_handle_t
    void *i2c_dev_handle_;  // opaque: i2c_master_dev_handle_t
    bool initialized_;
};

}  // namespace smart_glasses
