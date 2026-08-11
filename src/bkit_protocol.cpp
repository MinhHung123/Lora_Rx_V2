#include "bkit_protocol.h"
#include <string.h>

uint16_t bkit_compute_crc16(const uint8_t* data, size_t length) {
    uint16_t crc = 0xFFFF;
    if (data == NULL || length == 0) return 0;
    
    for (size_t i = 0; i < length; i++) {
        crc ^= ((uint16_t)data[i] << 8);
        for (uint8_t bit = 0; bit < 8; bit++) {
            if (crc & 0x8000) {
                crc = (crc << 1) ^ 0x1021;
            } else {
                crc <<= 1;
            }
        }
    }
    return crc;
}

size_t bkit_build_frame(const uint8_t* payload, uint16_t payload_len, uint8_t flags,
                        uint8_t* out_frame, size_t max_frame_len) {
    if (payload == NULL || payload_len == 0 || out_frame == NULL) return 0;
    if (max_frame_len < (size_t)(BKIT_HEADER_SIZE + payload_len)) return 0;

    bkit_header_t* header = (bkit_header_t*)out_frame;
    header->start_of_packet = BKIT_START_OF_PACKET;
    header->packet_length = payload_len;
    header->crc16 = bkit_compute_crc16(payload, payload_len);
    header->flags = flags;

    memcpy(out_frame + BKIT_HEADER_SIZE, payload, payload_len);

    return BKIT_HEADER_SIZE + payload_len;
}

bool bkit_parse_frame(const uint8_t* frame, size_t frame_len,
                      uint8_t* out_payload, uint16_t* out_payload_len, uint8_t* out_flags) {
    if (frame == NULL || frame_len < BKIT_HEADER_SIZE || out_payload == NULL) return false;

    const bkit_header_t* header = (const bkit_header_t*)frame;

    if (header->start_of_packet != BKIT_START_OF_PACKET) {
        Serial.println("Unavailable start byte");
        return false;
    }

    uint16_t expected_payload_len = header->packet_length;
    if (frame_len < (size_t)(BKIT_HEADER_SIZE + expected_payload_len)) {
        return false;
    }

    const uint8_t* payload_ptr = frame + BKIT_HEADER_SIZE;
    uint16_t computed_crc = bkit_compute_crc16(payload_ptr, expected_payload_len);

    if (computed_crc != header->crc16) {
        Serial.println("CRC Error");
        return false;
    }

    memcpy(out_payload, payload_ptr, expected_payload_len);
    if (out_payload_len) *out_payload_len = expected_payload_len;
    if (out_flags) *out_flags = header->flags;

    return true;
}
