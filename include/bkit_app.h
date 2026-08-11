#ifndef BKIT_APP_H
#define BKIT_APP_H

#include <stdint.h>
#include <stdbool.h>
#include "SensorData.pb.h"

typedef struct {
    uint32_t sensor_id;
    float    sensor_value;
    uint64_t timestamp;
    uint16_t payload_bytes;
    uint16_t frame_bytes;
    uint16_t uart_bytes_received;
} sensor_data_t;

#ifdef __cplusplus
extern "C" {
#endif

bool bkit_app_init(uint32_t baud_rate, int tx_pin, int rx_pin, int en_pin);
bool bkit_send_message(const sensor_data_t* data);
bool bkit_receive_message(sensor_data_t* data);
const uint8_t* bkit_get_last_frame(size_t* out_len);

#ifdef __cplusplus
}
#endif

#endif // BKIT_APP_H
