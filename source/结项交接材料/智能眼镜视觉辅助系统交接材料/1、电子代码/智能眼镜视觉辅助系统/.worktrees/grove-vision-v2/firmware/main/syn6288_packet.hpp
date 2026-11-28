// ─────────────────────────────────────────────────────────────
// syn6288_packet.hpp — SYN6288 中文语音合成指令包构造（header-only，无状态）
//
// 所属模块：alert_hardware_dispatcher 硬件输出（SYN6288 语音）
// 职责：
//   - 将语义化固定提示（AlertVoicePrompt / PersonVoicePrompt）
//     编码为 SYN6288 芯片可识别的 UART 合成帧
//   - 帧格式：0xFD 帧头 + 2 字节数据长度(大端) + 2 字节命令字
//     + 控制命令 + GB2312 文本 + 1 字节校验和
//   - 校验和 = 除校验和字节外所有字节的按位异或
//
// 全部函数为 inline 纯函数，不持有任何状态；
// 提示语义枚举定义在 alert_types.hpp。
// ─────────────────────────────────────────────────────────────

#pragma once

#include <cstddef>
#include <cstdint>

#include "alert_types.hpp"

namespace smart_glasses {

/// 行人语音提示（语义化分级）。
/// 供 build_person_packet 匹配对应的 GB2312 固定播报文本。
enum class PersonVoicePrompt : uint8_t {
    kReady,      ///< 系统已就绪播报
    kFar,        ///< 前方发现行人（远）
    kNear,       ///< 前方有人请注意（近）
    kImmediate,  ///< 前方行人很近请注意（很近）
};

/// 构造行人语音合成帧。
///
/// 将 PersonVoicePrompt 映射为对应的 GB2312 固定文本，并按
/// SYN6288 协议封装为完整帧写入 out 缓冲区。
///
/// @param prompt   行人提示等级（决定播报文本内容）
/// @param out      输出缓冲区（接收完整帧）
/// @param capacity out 缓冲区容量（字节）
/// @return 帧总长度（字节）；out 为 null 或容量不足时返回 0
inline size_t build_person_packet(PersonVoicePrompt prompt,
                                  uint8_t *out, size_t capacity)
{
    // 控制命令序列（嵌在 GB2312 文本前的 SSML 风格控制码）：
    //   [m4]  语速 4 级（较慢，便于听清）
    //   [v16] 音量 16 级（较大）
    //   [t5]  发音人音色 5
    static constexpr uint8_t kControl[] = {
        0x5B, 0x6D, 0x34, 0x5D,             // [m4]
        0x5B, 0x76, 0x31, 0x36, 0x5D,       // [v16]
        0x5B, 0x74, 0x35, 0x5D,             // [t5]
    };
    // 各提示等级对应的 GB2312 播报文本（每个汉字 2 字节）。
    static constexpr uint8_t kReadyText[] = {
        0xCF, 0xB5, 0xCD, 0xB3, 0xD2,
        0xD1, 0xBE, 0xCD, 0xD0, 0xF7,
    }; // 系统已就绪 (GB2312)
    static constexpr uint8_t kFarText[] = {
        0xC7, 0xB0, 0xB7, 0xBD, 0xB7, 0xA2,
        0xCF, 0xD6, 0xD0, 0xD0, 0xC8, 0xCB,
    }; // 前方发现行人 (GB2312)
    static constexpr uint8_t kNearText[] = {
        0xC7, 0xB0, 0xB7, 0xBD, 0xD3, 0xD0, 0xC8, 0xCB,
        0xC7, 0xEB, 0xD7, 0xA2, 0xD2, 0xE2,
    }; // 前方有人请注意 (GB2312, no comma)
    static constexpr uint8_t kImmediateText[] = {
        0xC7, 0xB0, 0xB7, 0xBD, 0xD0, 0xD0, 0xC8, 0xCB,
        0xBA, 0xDC, 0xBD, 0xFC, 0xC7, 0xEB, 0xD7, 0xA2,
        0xD2, 0xE2,
    }; // 前方行人很近请注意 (GB2312, no comma)

    // 默认播报「前方有人请注意」，再按提示等级覆盖为对应文本
    const uint8_t *text = kNearText;
    size_t text_length = sizeof(kNearText);
    if (prompt == PersonVoicePrompt::kReady) {
        text = kReadyText;
        text_length = sizeof(kReadyText);
    } else if (prompt == PersonVoicePrompt::kFar) {
        text = kFarText;
        text_length = sizeof(kFarText);
    } else if (prompt == PersonVoicePrompt::kImmediate) {
        text = kImmediateText;
        text_length = sizeof(kImmediateText);
    }

    // 帧布局：5 字节帧头 + 控制命令 + GB2312 文本 + 1 字节校验和
    constexpr size_t kHeaderLength = 5;
    constexpr size_t kChecksumLength = 1;
    const size_t packet_length =
        kHeaderLength + sizeof(kControl) + text_length + kChecksumLength;
    if (out == nullptr || capacity < packet_length) return 0;

    // 帧头字节：0xFD 固定帧头
    out[0] = 0xFD;
    // 数据长度 = 控制命令 + 文本 + 3 字节（2 字节命令字 + 1 字节校验和），
    // 大端序（高字节在前）
    const uint16_t payload_length = static_cast<uint16_t>(
        sizeof(kControl) + text_length + 3);
    out[1] = static_cast<uint8_t>((payload_length >> 8) & 0xFF);
    out[2] = static_cast<uint8_t>(payload_length & 0xFF);
    // 命令字：0x01 文本合成命令，0x00 保留参数
    out[3] = 0x01;
    out[4] = 0x00;
    // 依次填充控制命令序列与 GB2312 文本
    for (size_t i = 0; i < sizeof(kControl); ++i) {
        out[kHeaderLength + i] = kControl[i];
    }
    for (size_t i = 0; i < text_length; ++i) {
        out[kHeaderLength + sizeof(kControl) + i] = text[i];
    }

    // 校验和：对除校验和字节外所有字节做按位异或
    uint8_t checksum = 0;
    for (size_t i = 0; i < packet_length - kChecksumLength; ++i) {
        checksum ^= out[i];
    }
    out[packet_length - kChecksumLength] = checksum;
    return packet_length;
}

/// 构造通用语音合成帧。
///
/// 行人提示（kReady / kPedestrianFar / kPedestrianNear /
/// kPedestrianImmediate）直接转调 build_person_packet；
/// 车辆提示（kVehicleNear / kVehicleImmediate）在此编码；
/// 其余提示返回 0（不支持）。
///
/// @param prompt   语义化固定提示（AlertVoicePrompt）
/// @param out      输出缓冲区（接收完整帧）
/// @param capacity out 缓冲区容量（字节）
/// @return 帧总长度（字节）；不支持/缓冲区不足/out 为 null 时返回 0
inline size_t build_voice_packet(AlertVoicePrompt prompt,
                                 uint8_t *out, size_t capacity)
{
    // 行人提示与 PersonVoicePrompt 一一对应，直接复用
    switch (prompt) {
    case AlertVoicePrompt::kReady:
        return build_person_packet(PersonVoicePrompt::kReady, out, capacity);
    case AlertVoicePrompt::kPedestrianFar:
        return build_person_packet(PersonVoicePrompt::kFar, out, capacity);
    case AlertVoicePrompt::kPedestrianNear:
        return build_person_packet(PersonVoicePrompt::kNear, out, capacity);
    case AlertVoicePrompt::kPedestrianImmediate:
        return build_person_packet(PersonVoicePrompt::kImmediate, out, capacity);
    default:
        break;
    }

    // 控制命令序列（与 build_person_packet 相同）
    static constexpr uint8_t kControl[] = {
        0x5B, 0x6D, 0x34, 0x5D,             // [m4]
        0x5B, 0x76, 0x31, 0x36, 0x5D,       // [v16]
        0x5B, 0x74, 0x35, 0x5D,             // [t5]
    };
    // 车辆提示对应的 GB2312 播报文本（每个汉字 2 字节）。
    static constexpr uint8_t kVehicleNearText[] = {
        0xC7, 0xB0, 0xB7, 0xBD, 0xB3, 0xB5, 0xC1, 0xBE,
        0xBD, 0xD3, 0xBD, 0xFC, 0xC7, 0xEB, 0xD7, 0xA2,
        0xD2, 0xE2,
    }; // 前方车辆接近请注意 (GB2312)
    static constexpr uint8_t kVehicleImmediateText[] = {
        0xC7, 0xB0, 0xB7, 0xBD, 0xB3, 0xB5, 0xC1, 0xBE,
        0xBA, 0xDC, 0xBD, 0xFC, 0xC7, 0xEB, 0xC1, 0xA2,
        0xBC, 0xB4, 0xD7, 0xA2, 0xD2, 0xE2,
    }; // 前方车辆很近请立即注意 (GB2312)

    // 按提示等级选定车辆播报文本；非车辆提示不支持，返回 0
    const uint8_t *text = nullptr;
    size_t text_length = 0;
    if (prompt == AlertVoicePrompt::kVehicleNear) {
        text = kVehicleNearText;
        text_length = sizeof(kVehicleNearText);
    } else if (prompt == AlertVoicePrompt::kVehicleImmediate) {
        text = kVehicleImmediateText;
        text_length = sizeof(kVehicleImmediateText);
    } else {
        return 0;
    }

    // 帧布局：5 字节帧头 + 控制命令 + GB2312 文本 + 1 字节校验和
    constexpr size_t kHeaderLength = 5;
    constexpr size_t kChecksumLength = 1;
    const size_t packet_length =
        kHeaderLength + sizeof(kControl) + text_length + kChecksumLength;
    if (out == nullptr || capacity < packet_length) return 0;

    // 帧头 + 大端数据长度 + 命令字（与 build_person_packet 一致）
    out[0] = 0xFD;
    const uint16_t payload_length = static_cast<uint16_t>(
        sizeof(kControl) + text_length + 3);
    out[1] = static_cast<uint8_t>((payload_length >> 8) & 0xFF);
    out[2] = static_cast<uint8_t>(payload_length & 0xFF);
    out[3] = 0x01;
    out[4] = 0x00;
    // 依次填充控制命令序列与 GB2312 文本
    for (size_t i = 0; i < sizeof(kControl); ++i) {
        out[kHeaderLength + i] = kControl[i];
    }
    for (size_t i = 0; i < text_length; ++i) {
        out[kHeaderLength + sizeof(kControl) + i] = text[i];
    }

    // 校验和：对除校验和字节外所有字节做按位异或
    uint8_t checksum = 0;
    for (size_t i = 0; i < packet_length - kChecksumLength; ++i) {
        checksum ^= out[i];
    }
    out[packet_length - kChecksumLength] = checksum;
    return packet_length;
}

/// 便捷入口：构造「前方有人请注意」行人语音帧。
/// 等价于 build_person_packet(PersonVoicePrompt::kNear, ...)。
inline size_t build_near_person_packet(uint8_t *out, size_t capacity)
{
    return build_person_packet(PersonVoicePrompt::kNear, out, capacity);
}

}  // namespace smart_glasses
