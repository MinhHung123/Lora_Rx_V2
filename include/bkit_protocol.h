#ifndef BKIT_PROTOCOL_H
#define BKIT_PROTOCOL_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <Arduino.h>

#define BKIT_START_OF_PACKET  0x7E
#define BKIT_HEADER_SIZE      6
#define BKIT_MAX_PAYLOAD_SIZE 256
#define BKIT_MAX_FRAME_SIZE   (BKIT_HEADER_SIZE + BKIT_MAX_PAYLOAD_SIZE)

#pragma pack(push, 1)
typedef struct {
    uint8_t  start_of_packet; // 0x7E
    uint16_t packet_length;   // Payload length in bytes (little-endian)
    uint16_t crc16;           // CRC-16 of payload (little-endian)
    uint8_t  flags;           // Optional flags / key info
} bkit_header_t;
#pragma pack(pop)

#ifdef __cplusplus
extern "C" {
#endif

uint16_t bkit_compute_crc16(const uint8_t* data, size_t length);
size_t bkit_build_frame(const uint8_t* payload, uint16_t payload_len, uint8_t flags,
                        uint8_t* out_frame, size_t max_frame_len);
bool bkit_parse_frame(const uint8_t* frame, size_t frame_len,
                      uint8_t* out_payload, uint16_t* out_payload_len, uint8_t* out_flags);

#ifdef __cplusplus
}
#endif

#endif // BKIT_PROTOCOL_H
