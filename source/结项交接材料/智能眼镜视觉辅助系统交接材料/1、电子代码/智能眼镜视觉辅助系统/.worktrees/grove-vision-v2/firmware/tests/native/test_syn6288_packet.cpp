#include <cassert>
#include <cstddef>
#include <cstdint>

#include "syn6288_packet.hpp"

int main()
{
    uint8_t packet[64]{};
    const size_t length = smart_glasses::build_person_packet(
        smart_glasses::PersonVoicePrompt::kNear, packet, sizeof(packet));

    assert(length == 33);
    assert(packet[0] == 0xFD);
    assert(packet[1] == 0x00);
    assert(packet[2] == 0x1E);
    assert(packet[3] == 0x01);
    assert(packet[4] == 0x00);
    const uint8_t expected_payload[] = {
        0x5B, 0x6D, 0x34, 0x5D,             // [m4]
        0x5B, 0x76, 0x31, 0x36, 0x5D,       // [v16]
        0x5B, 0x74, 0x35, 0x5D,             // [t5]
        0xC7, 0xB0, 0xB7, 0xBD, 0xD3, 0xD0, 0xC8, 0xCB,
        0xC7, 0xEB, 0xD7, 0xA2, 0xD2, 0xE2,
    };
    for (size_t i = 0; i < sizeof(expected_payload); ++i) {
        assert(packet[5 + i] == expected_payload[i]);
    }
    assert(packet[5 + sizeof(expected_payload)] == 0x99);

    const size_t far_length = smart_glasses::build_person_packet(
        smart_glasses::PersonVoicePrompt::kFar, packet, sizeof(packet));
    assert(far_length == 31);
    assert(packet[0] == 0xFD);
    assert(packet[1] == 0x00);
    assert(packet[2] == 0x1C);
    const uint8_t expected_far_text[] = {
        0xC7, 0xB0, 0xB7, 0xBD, 0xB7, 0xA2,
        0xCF, 0xD6, 0xD0, 0xD0, 0xC8, 0xCB,
    };
    for (size_t i = 0; i < sizeof(expected_far_text); ++i) {
        assert(packet[18 + i] == expected_far_text[i]);
    }

    const size_t immediate_length = smart_glasses::build_person_packet(
        smart_glasses::PersonVoicePrompt::kImmediate, packet, sizeof(packet));
    assert(immediate_length == 37);
    assert(packet[0] == 0xFD);
    assert(packet[1] == 0x00);
    assert(packet[2] == 0x22);
    const uint8_t expected_immediate_text[] = {
        0xC7, 0xB0, 0xB7, 0xBD, 0xD0, 0xD0, 0xC8, 0xCB,
        0xBA, 0xDC, 0xBD, 0xFC, 0xC7, 0xEB, 0xD7, 0xA2,
        0xD2, 0xE2,
    };
    for (size_t i = 0; i < sizeof(expected_immediate_text); ++i) {
        assert(packet[18 + i] == expected_immediate_text[i]);
    }

    for (size_t i = 0; i < immediate_length - 1; ++i) {
        uint8_t checksum = 0;
        for (size_t j = 0; j < immediate_length - 1; ++j) checksum ^= packet[j];
        assert(packet[immediate_length - 1] == checksum);
        break;
    }

    const size_t vehicle_near_length = smart_glasses::build_voice_packet(
        smart_glasses::AlertVoicePrompt::kVehicleNear,
        packet, sizeof(packet));
    assert(vehicle_near_length == 37);
    const uint8_t expected_vehicle_near_text[] = {
        0xC7, 0xB0, 0xB7, 0xBD, 0xB3, 0xB5, 0xC1, 0xBE,
        0xBD, 0xD3, 0xBD, 0xFC, 0xC7, 0xEB, 0xD7, 0xA2,
        0xD2, 0xE2,
    };
    for (size_t i = 0; i < sizeof(expected_vehicle_near_text); ++i) {
        assert(packet[18 + i] == expected_vehicle_near_text[i]);
    }

    const size_t vehicle_immediate_length = smart_glasses::build_voice_packet(
        smart_glasses::AlertVoicePrompt::kVehicleImmediate,
        packet, sizeof(packet));
    assert(vehicle_immediate_length == 41);
    const uint8_t expected_vehicle_immediate_text[] = {
        0xC7, 0xB0, 0xB7, 0xBD, 0xB3, 0xB5, 0xC1, 0xBE,
        0xBA, 0xDC, 0xBD, 0xFC, 0xC7, 0xEB, 0xC1, 0xA2,
        0xBC, 0xB4, 0xD7, 0xA2, 0xD2, 0xE2,
    };
    for (size_t i = 0; i < sizeof(expected_vehicle_immediate_text); ++i) {
        assert(packet[18 + i] == expected_vehicle_immediate_text[i]);
    }
    assert(vehicle_near_length != vehicle_immediate_length);
    assert(smart_glasses::build_voice_packet(
        smart_glasses::AlertVoicePrompt::kNone,
        packet, sizeof(packet)) == 0);
    return 0;
}
