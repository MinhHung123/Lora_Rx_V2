#include "task_server_iot.h"
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

static QueueHandle_t xIotQueue = NULL;
static WiFiClient wifiClient;
static PubSubClient mqttClient(wifiClient);

// Cấu hình chân LED báo trạng thái WiFi
// Chân số 8 vật lý trên chip ESP-WROOM-32 (schematic U5) là GPIO 32 (LED1).
// (Lưu ý: Tuyệt đối không dùng GPIO 8 vì là chân Flash SPI SD1 gây treo chip).
#define WIFI_STATUS_LED_PIN 32

bool task_server_iot_enqueue(const iot_telemetry_data_t* data) {
    if (xIotQueue == NULL || data == NULL) return false;
    // Non-blocking queue send (timeout 0) so receiver task is never delayed
    return (xQueueSend(xIotQueue, data, 0) == pdPASS);
}

static void update_wifi_led(bool connected) {
    static uint32_t last_toggle_time = 0;
    static bool led_state = false;
    static bool pin_initialized = false;

    if (!pin_initialized) {
        pinMode(WIFI_STATUS_LED_PIN, OUTPUT);
        digitalWrite(WIFI_STATUS_LED_PIN, LOW);
        pin_initialized = true;
    }

    if (connected) {
        uint32_t now = millis();
        // Chớp tắt 0.5s (500ms) một lần khi kết nối WiFi thành công
        if (now - last_toggle_time >= 500) {
            last_toggle_time = now;
            led_state = !led_state;
            digitalWrite(WIFI_STATUS_LED_PIN, led_state ? HIGH : LOW);
        }
    } else {
        // Tắt đèn khi không có kết nối WiFi
        if (led_state) {
            led_state = false;
            digitalWrite(WIFI_STATUS_LED_PIN, LOW);
        }
    }
}

static bool last_wifi_connected = false;
static uint32_t last_wifi_retry_time = 0;

static bool connect_wifi_with_backoff(void) {
    wl_status_t status = WiFi.status();
    uint32_t now = millis();

    if (status == WL_CONNECTED) {
        if (!last_wifi_connected) {
            last_wifi_connected = true;
            Serial.printf("[WiFi] 🌐 Kết nối WiFi THÀNH CÔNG! (SSID: %s | IP: %s | RSSI: %d dBm)\n",
                          WIFI_SSID, WiFi.localIP().toString().c_str(), WiFi.RSSI());
        }
        return true;
    }

    if (last_wifi_connected) {
        last_wifi_connected = false;
        Serial.printf("[WiFi] ⚠️ Mất kết nối WiFi! Mã trạng thái: %d\n", (int)status);
    }

    // Retries every 3 seconds if WiFi is disconnected (non-blocking)
    if (last_wifi_retry_time != 0 && (now - last_wifi_retry_time < 3000)) {
        return false;
    }

    last_wifi_retry_time = now;
    Serial.printf("[WiFi] 🔄 Đang thử kết nối WiFi (SSID: %s)... Trạng thái hiện tại: %d\n", WIFI_SSID, (int)status);

    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);

    return false;
}

static bool send_http_telemetry(const char* json_payload) {
    if (WiFi.status() != WL_CONNECTED) return false;

    HTTPClient http;
    char url[256];
    snprintf(url, sizeof(url), "http://%s/api/v1/%s/telemetry", CORE_IOT_SERVER_HOST, CORE_IOT_ACCESS_TOKEN);

    http.begin(url);
    http.addHeader("Content-Type", "application/json");

    int http_code = http.POST((uint8_t*)json_payload, strlen(json_payload));
    bool success = (http_code == HTTP_CODE_OK || http_code == 201 || http_code == 200);

    http.end();
    return success;
}

static bool send_mqtt_telemetry(const char* json_payload) {
    if (WiFi.status() != WL_CONNECTED) return false;

    if (!mqttClient.connected()) {
        mqttClient.setServer(CORE_IOT_SERVER_HOST, CORE_IOT_MQTT_PORT);
        String client_id = "ESP32_RX_" + String((uint32_t)ESP.getEfuseMac(), HEX);

        // ThingsBoard / CoreIoT uses Access Token as MQTT Username
        if (!mqttClient.connect(client_id.c_str(), CORE_IOT_ACCESS_TOKEN, NULL)) {
            return false;
        }
        Serial.println("[MQTT] ✅ Đã kết nối MQTT Broker!");
    }

    // Standard ThingsBoard / CoreIoT telemetry topic
    return mqttClient.publish("v1/devices/me/telemetry", json_payload);
}

static void vTaskServerIotRunner(void *pvParameters) {
    (void) pvParameters;

    iot_telemetry_data_t item;
    for (;;) {
        // Continuous non-blocking WiFi status check & auto-reconnect
        bool wifi_ok = connect_wifi_with_backoff();

        // Cập nhật trạng thái chớp tắt LED mỗi 0.5s khi có WiFi
        update_wifi_led(wifi_ok);

        // Wait for incoming telemetry item from receiver task queue (max 200ms)
        if (xQueueReceive(xIotQueue, &item, pdMS_TO_TICKS(200)) == pdTRUE) {
            if (wifi_ok) {
                uint32_t total_expected = item.total_received + item.lost_count;
                float loss_rate = (total_expected > 0) ? ((float)item.lost_count / (float)total_expected * 100.0f) : 0.0f;

                // Create JSON document
                StaticJsonDocument<512> doc;
                doc["sequence_id"] = item.sequence_id;
                doc["sensor_value"] = item.sensor_value;
                doc["total_received"] = item.total_received;
                doc["lost_count"] = item.lost_count;
                doc["loss_rate_percent"] = loss_rate;
                doc["payload_bytes"] = item.payload_bytes;
                doc["frame_bytes"] = item.frame_bytes;
                doc["uart_bytes_received"] = item.uart_bytes_received;

                // Full formatted text string with sensor data and packet statistics
                char text_buf[256];
                snprintf(text_buf, sizeof(text_buf),
                         "[RX EVENT #%u] Sensor ID: %u | Value: %.2f degC | Payload: %u B | Frame: %u B | UART Read: %u B | Total Recv: %u | Lost: %u | Loss Rate: %.2f %%",
                         (unsigned int)item.total_received, (unsigned int)item.sequence_id,
                         item.sensor_value,
                         (unsigned int)item.payload_bytes, (unsigned int)item.frame_bytes, (unsigned int)item.uart_bytes_received,
                         (unsigned int)item.total_received, (unsigned int)item.lost_count,
                         loss_rate);
                doc["status_text"] = text_buf;

                char json_buf[512];
                serializeJson(doc, json_buf, sizeof(json_buf));

                if (!send_mqtt_telemetry(json_buf)) {
                    send_http_telemetry(json_buf);
                }
            } else {
                Serial.println("[IoT Task] ⚠️ Đã nhận dữ liệu từ RS485 nhưng chưa có kết nối WiFi!");
            }
        }

        if (wifi_ok && mqttClient.connected()) {
            mqttClient.loop();
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void task_server_iot_init(void) {
    xIotQueue = xQueueCreate(20, sizeof(iot_telemetry_data_t));
    if (xIotQueue == NULL) {
        Serial.println("❌ [IoT Task] Lỗi khởi tạo Queue FreeRTOS!");
        return;
    }

    xTaskCreate(
        vTaskServerIotRunner,
        "IotServerTask",
        8192, // Stack size for WiFi & TLS/HTTP stack
        NULL,
        1,    // Priority 1
        NULL
    );
}
