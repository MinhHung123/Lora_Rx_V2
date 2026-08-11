#ifndef TASK_SERVER_IOT_H
#define TASK_SERVER_IOT_H

#include <stdint.h>
#include <stdbool.h>

// WiFi Configuration
// Lưu ý: ESP32 chỉ hỗ trợ băng tần 2.4GHz, không dùng mạng 5GHz (_5G)
#ifndef WIFI_SSID
#define WIFI_SSID "Hoa Su BK 4.0"
#endif

#ifndef WIFI_PASS
#define WIFI_PASS "123456789"
#endif

// Core IoT Device Access Token
#define CORE_IOT_ACCESS_TOKEN "4IH0it53b0noXBBzdqlQ"

// Core IoT Server Endpoint (Default ThingsBoard / CoreIoT host)
#define CORE_IOT_SERVER_HOST "app.coreiot.io"
#define CORE_IOT_MQTT_PORT   1883

// WiFi reconnect retry interval
#define WIFI_RETRY_INTERVAL_MS 500

// Telemetry queue data structure
typedef struct {
    uint32_t sequence_id;
    float sensor_value;
    uint64_t node_timestamp_ms;
    uint32_t total_received;
    uint32_t lost_count;
    uint32_t newly_lost_gap;
    uint16_t payload_bytes;
    uint16_t frame_bytes;
    uint16_t uart_bytes_received;
} iot_telemetry_data_t;

// Initialize IoT Server Task and FreeRTOS Queue
void task_server_iot_init(void);

// Enqueue telemetry data from receiver task to publish to Core IoT server
bool task_server_iot_enqueue(const iot_telemetry_data_t* data);

#endif // TASK_SERVER_IOT_H
