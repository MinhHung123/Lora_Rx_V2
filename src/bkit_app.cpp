#include "bkit_app.h"
#include "bkit_protocol.h"
#include "bkit_hw_uart.h"
#include <pb_encode.h>
#include <pb_decode.h>
#include <string.h>
#include <Arduino.h>

static uint8_t last_tx_frame[BKIT_MAX_FRAME_SIZE];
static size_t last_tx_frame_len = 0;

static uint8_t rx_buffer[BKIT_MAX_FRAME_SIZE];
static size_t rx_buffer_len = 0;

bool bkit_app_init(uint32_t baud_rate, int tx_pin, int rx_pin, int en_pin) {
    return hw_init(baud_rate, tx_pin, rx_pin, en_pin);
}

const uint8_t* bkit_get_last_frame(size_t* out_len) {
    if (out_len) *out_len = last_tx_frame_len;
    return last_tx_frame;
}

bool bkit_send_message(const sensor_data_t* data) {
    if (data == NULL) return false;

    SensorData msg = SensorData_init_zero;
    msg.sensor_id = data->sensor_id;
    msg.sensor_value = data->sensor_value;
    msg.timestamp = data->timestamp;

    uint8_t payload_buffer[BKIT_MAX_PAYLOAD_SIZE];
    pb_ostream_t stream = pb_ostream_from_buffer(payload_buffer, sizeof(payload_buffer));

    if (!pb_encode(&stream, SensorData_fields, &msg)) {
        return false;
    }
    size_t payload_len = stream.bytes_written;

    last_tx_frame_len = bkit_build_frame(payload_buffer, (uint16_t)payload_len, 0x00,
                                         last_tx_frame, sizeof(last_tx_frame));
    if (last_tx_frame_len == 0) {
        return false;
    }

    return hw_send_bytes(last_tx_frame, last_tx_frame_len);
}

bool bkit_receive_message(sensor_data_t* data) {
    if (data == NULL) return false;

    static uint32_t last_byte_rx_time = 0;
    uint32_t now = millis();

    uint8_t raw_incoming[128];
    size_t raw_count = 0;

    uint8_t byte;
    while (hw_receive_byte(&byte)) {
        last_byte_rx_time = now;

        if (raw_count < sizeof(raw_incoming)) {
            raw_incoming[raw_count++] = byte;
        }

        if (rx_buffer_len == 0 && byte != BKIT_START_OF_PACKET) {
            continue; // Skip bytes until Start-of-Packet (0x7E)
        }
        if (rx_buffer_len < sizeof(rx_buffer)) {
            rx_buffer[rx_buffer_len++] = byte;
        } else {
            Serial.println("[BKIT RX] ⚠️ Bộ đệm tràn! Tái thiết lập bộ đệm.");
            rx_buffer_len = 0; // Overflow reset
        }
    }

    // Print raw UART bytes received if any
    if (raw_count > 0) {
        Serial.printf("[UART RX] 📥 Nhận %u bytes thô từ RS485/UART2: ", (unsigned int)raw_count);
        for (size_t i = 0; i < raw_count; i++) {
            Serial.printf("%02X ", raw_incoming[i]);
        }
        Serial.println();
    }

    // Timeout resynchronization: If buffer has incomplete frame but no bytes received for > 300ms, discard lead byte
    if (rx_buffer_len > 0 && (now - last_byte_rx_time > 300)) {
        Serial.printf("[BKIT RX] ⏳ Quá thời gian chờ khung truyền (%u bytes dở dang)! Tái đồng bộ 0x7E...\n", (unsigned int)rx_buffer_len);
        memmove(rx_buffer, rx_buffer + 1, rx_buffer_len - 1);
        rx_buffer_len--;
    }

    if (rx_buffer_len < BKIT_HEADER_SIZE) {
        return false;
    }

    const bkit_header_t* header = (const bkit_header_t*)rx_buffer;

    // Validate payload length in packet header
    if (header->packet_length > BKIT_MAX_PAYLOAD_SIZE || header->packet_length == 0) {
        Serial.printf("[BKIT RX] ❌ Header không hợp lệ! (Độ dài payload: %u bytes). Bỏ mốc 0x7E lỗi.\n", header->packet_length);
        memmove(rx_buffer, rx_buffer + 1, rx_buffer_len - 1);
        rx_buffer_len--;
        return false;
    }

    uint16_t expected_total_len = BKIT_HEADER_SIZE + header->packet_length;

    // Check if full frame (header + payload) has arrived
    if (rx_buffer_len >= expected_total_len) {
        uint8_t payload[BKIT_MAX_PAYLOAD_SIZE];
        uint16_t payload_len = 0;
        uint8_t flags = 0;

        if (bkit_parse_frame(rx_buffer, expected_total_len, payload, &payload_len, &flags)) {
            SensorData msg = SensorData_init_zero;
            pb_istream_t stream = pb_istream_from_buffer(payload, payload_len);

            if (pb_decode(&stream, SensorData_fields, &msg)) {
                data->sensor_id = msg.sensor_id;
                data->sensor_value = msg.sensor_value;
                data->timestamp = msg.timestamp;
                data->payload_bytes = payload_len;
                data->frame_bytes = expected_total_len;
                data->uart_bytes_received = raw_count;

                // Shift out parsed frame from buffer
                size_t remaining = rx_buffer_len - expected_total_len;
                if (remaining > 0) {
                    memmove(rx_buffer, rx_buffer + expected_total_len, remaining);
                }
                rx_buffer_len = remaining;
                return true;
            } else {
                Serial.printf("[BKIT RX] ❌ Lỗi giải mã NanoPB/Protobuf! (Payload length: %u bytes)\n", payload_len);
            }
        } else {
            Serial.printf("[BKIT RX] ❌ Lỗi kiểm tra CRC16! Header CRC: 0x%04X (Full frame len: %u)\n", header->crc16, expected_total_len);
        }

        // CRC check failed or corrupted packet structure -> drop byte and resynchronize to next 0x7E
        memmove(rx_buffer, rx_buffer + 1, rx_buffer_len - 1);
        rx_buffer_len--;
    }

    return false;
}
