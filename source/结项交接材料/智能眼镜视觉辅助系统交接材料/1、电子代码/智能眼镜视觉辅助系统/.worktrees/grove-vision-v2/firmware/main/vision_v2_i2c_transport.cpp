// ============================================================
// vision_v2_i2c_transport.cpp
//  Grove Vision AI V2 I2C 真实传输 — SSCMA 协议
//
// 协议依据: Seeed SSCMA_MICRO (MIT)
//   https://github.com/Seeed-Studio/Seeed_Arduino_SSCMA
//
// 到货前 CONFIG_V2_HARDWARE_VERIFIED=n:
//   begin() 返回 false, 固件降级为 VisionV2UnverifiedTransport
//
// 到货后 CONFIG_V2_HARDWARE_VERIFIED=y:
//   真实 I2C 初始化 + SSCMA INVOKE 协议
// ============================================================

#include "vision_v2_i2c_transport.hpp"

#include <cstring>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "v2_i2c";

// ── Kconfig 默认值 (未启用时使用) ──────────────────────

#ifndef CONFIG_V2_I2C_SDA_GPIO
#define CONFIG_V2_I2C_SDA_GPIO 5
#endif
#ifndef CONFIG_V2_I2C_SCL_GPIO
#define CONFIG_V2_I2C_SCL_GPIO 6
#endif
#ifndef CONFIG_V2_I2C_ADDRESS
#define CONFIG_V2_I2C_ADDRESS 0x62
#endif
#ifndef CONFIG_V2_I2C_FREQ_HZ
#define CONFIG_V2_I2C_FREQ_HZ 100000
#endif

// ── SSCMA 协议常量 ─────────────────────────────────────
// 依据 SSCMA_MICRO / Seeed_Arduino_SSCMA
// 写格式: [target_id=0x00] [len_L] [len_H] + payload
// 读格式: [len_L] [len_H] + response_data
static constexpr uint8_t  kSscmaTargetId    = 0x00;
static constexpr uint32_t kInvokeTimeoutMs  = 2000;  // NPU 推理+传输超时
static constexpr uint32_t kPollIntervalMs   = 5;     // 轮询间隔

namespace smart_glasses {

VisionV2I2cTransport::VisionV2I2cTransport(int sda_pin, int scl_pin,
                                           uint8_t dev_addr, uint32_t freq_hz)
    : sda_pin_(sda_pin), scl_pin_(scl_pin),
      dev_addr_(dev_addr), freq_hz_(freq_hz),
      i2c_bus_handle_(nullptr), i2c_dev_handle_(nullptr),
      initialized_(false) {}

/// 析构：逆序释放 I2C 资源——先移除设备句柄，再删除总线句柄。
VisionV2I2cTransport::~VisionV2I2cTransport()
{
    // 先注销设备（挂在总线上的从机），再释放总线本身
    if (i2c_dev_handle_ != nullptr) {
        i2c_master_bus_rm_device(
            static_cast<i2c_master_dev_handle_t>(i2c_dev_handle_));
        i2c_dev_handle_ = nullptr;
    }
    if (i2c_bus_handle_ != nullptr) {
        i2c_del_master_bus(
            static_cast<i2c_master_bus_handle_t>(i2c_bus_handle_));
        i2c_bus_handle_ = nullptr;
    }
    initialized_ = false;
}

bool VisionV2I2cTransport::begin()
{
#ifdef CONFIG_V2_HARDWARE_VERIFIED
    // ── 实机已验证：初始化 I2C ────────────────────────
    const i2c_port_t i2c_port = I2C_NUM_0;
    const int sda = CONFIG_V2_I2C_SDA_GPIO;
    const int scl = CONFIG_V2_I2C_SCL_GPIO;
    const uint8_t addr = static_cast<uint8_t>(CONFIG_V2_I2C_ADDRESS);
    const uint32_t freq = static_cast<uint32_t>(CONFIG_V2_I2C_FREQ_HZ);

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = i2c_port,
        .sda_io_num = static_cast<gpio_num_t>(sda),
        .scl_io_num = static_cast<gpio_num_t>(scl),
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .intr_priority = 0,
        .trans_queue_depth = 0,
        .flags = {},
    };

    esp_err_t err = i2c_new_master_bus(&bus_cfg,
        reinterpret_cast<i2c_master_bus_handle_t *>(&i2c_bus_handle_));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C bus init failed: %s", esp_err_to_name(err));
        return false;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = freq,
        .scl_wait_us = 0,
        .flags = {},
    };

    err = i2c_master_bus_add_device(
        static_cast<i2c_master_bus_handle_t>(i2c_bus_handle_),
        &dev_cfg,
        reinterpret_cast<i2c_master_dev_handle_t *>(&i2c_dev_handle_));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C add device failed: %s", esp_err_to_name(err));
        return false;
    }

    // 探测设备（非致命 — 仅日志）
    err = i2c_master_probe(
        static_cast<i2c_master_bus_handle_t>(i2c_bus_handle_),
        addr, pdMS_TO_TICKS(100));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "V2 probe at 0x%02X failed: %s "
                 "(check power/wiring/I2C pull-ups/level shifters)",
                 addr, esp_err_to_name(err));
        i2c_master_bus_rm_device(
            static_cast<i2c_master_dev_handle_t>(i2c_dev_handle_));
        i2c_dev_handle_ = nullptr;
        i2c_del_master_bus(
            static_cast<i2c_master_bus_handle_t>(i2c_bus_handle_));
        i2c_bus_handle_ = nullptr;
        return false;
    } else {
        ESP_LOGI(TAG, "V2 detected at 0x%02X (SDA=GPIO%d SCL=GPIO%d @ %" PRIu32 "Hz)",
                 addr, sda, scl, freq);
    }

    initialized_ = true;
    return true;
#else
    // ── 到货前：硬件未验证，禁止访问 I2C ─────────────────
    ESP_LOGW(TAG, "V2_HARDWARE_VERIFIED is disabled — "
             "I2C init blocked (safety gate). "
             "Using VisionV2UnverifiedTransport fallback.");
    ESP_LOGW(TAG, "Expected I2C pins: SDA=GPIO%d D4, SCL=GPIO%d D5, addr=0x%02X",
             CONFIG_V2_I2C_SDA_GPIO, CONFIG_V2_I2C_SCL_GPIO,
             static_cast<unsigned>(CONFIG_V2_I2C_ADDRESS));
    initialized_ = false;
    return false;
#endif
}

bool VisionV2I2cTransport::request_invoke()
{
#ifdef CONFIG_V2_HARDWARE_VERIFIED
    if (!initialized_ || i2c_dev_handle_ == nullptr) return false;

    // 构造 SSCMA INVOKE 命令
    // 格式: [target_id] [len_L] [len_H] "AT+INVOKE=1,0,1\r\n"
    constexpr const char *cmd = "AT+INVOKE=1,0,1\r\n";
    const size_t cmd_len = std::strlen(cmd);
    uint8_t tx_buf[64];
    tx_buf[0] = kSscmaTargetId;                     // target_id
    tx_buf[1] = static_cast<uint8_t>(cmd_len & 0xFF); // len_L
    tx_buf[2] = static_cast<uint8_t>((cmd_len >> 8) & 0xFF); // len_H
    std::memcpy(tx_buf + 3, cmd, cmd_len);
    const size_t total = 3 + cmd_len;

    esp_err_t err = i2c_master_transmit(
        static_cast<i2c_master_dev_handle_t>(i2c_dev_handle_),
        tx_buf, total, pdMS_TO_TICKS(500));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "INVOKE write failed: %s", esp_err_to_name(err));
        return false;
    }
    return true;
#else
    return false;
#endif
}

int VisionV2I2cTransport::read_event(char *buffer, size_t capacity,
                                      uint32_t timeout_ms)
{
#ifdef CONFIG_V2_HARDWARE_VERIFIED
    if (!initialized_ || i2c_dev_handle_ == nullptr || buffer == nullptr)
        return -1;

    const uint32_t deadline_ms = xTaskGetTickCount() * portTICK_PERIOD_MS
                                 + timeout_ms;

    // 轮询等待数据就绪
    while (true) {
        // 读 2 字节获取可用长度
        uint8_t len_buf[2] = {};
        esp_err_t err = i2c_master_receive(
            static_cast<i2c_master_dev_handle_t>(i2c_dev_handle_),
            len_buf, 2, pdMS_TO_TICKS(kPollIntervalMs));
        if (err != ESP_OK) {
            // 超时重试
            if ((xTaskGetTickCount() * portTICK_PERIOD_MS) >= deadline_ms) {
                return -1;  // 总超时
            }
            continue;
        }

        const uint16_t available =
            static_cast<uint16_t>(len_buf[0]) |
            (static_cast<uint16_t>(len_buf[1]) << 8);

        if (available == 0) {
            if ((xTaskGetTickCount() * portTICK_PERIOD_MS) >= deadline_ms) {
                return -1;
            }
            vTaskDelay(pdMS_TO_TICKS(kPollIntervalMs));
            continue;
        }

        // 有数据 — 读取完整响应
        if (available >= capacity) {
            ESP_LOGW(TAG, "Response too large (%u >= %u)", available,
                     static_cast<unsigned>(capacity));
            return -1;
        }

        err = i2c_master_receive(
            static_cast<i2c_master_dev_handle_t>(i2c_dev_handle_),
            reinterpret_cast<uint8_t *>(buffer),
            available, pdMS_TO_TICKS(500));
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Read response failed: %s", esp_err_to_name(err));
            return -1;
        }

        buffer[available] = '\0';
        return static_cast<int>(available);
    }
#else
    (void)buffer;
    (void)capacity;
    (void)timeout_ms;
    return -1;
#endif
}

}  // namespace smart_glasses
