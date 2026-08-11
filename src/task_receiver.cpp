#include "task_receiver.h"
#include "bkit_app.h"
#include "bkit_protocol.h"
#include "bkit_hw_uart.h"
#include "task_server_iot.h"
#include <stdio.h>
#include <Preferences.h>
#include <esp_system.h>

// Helper to manually reset all statistics back to 0
static void reset_stats_to_zero(Preferences &prefs, uint32_t &total_recv, uint32_t &lost_count, 
                                uint32_t &last_seq, bool &has_saved_state, const char* reason_str) {
    prefs.clear();
    total_recv = 0;
    lost_count = 0;
    last_seq = 0;
    has_saved_state = false;
    Serial.printf("\n🔄 [RESET BAN ĐẦU] %s -> Đặt lại toàn bộ thống kê (Đã nhận = 0, Đã rớt = 0)!\n\n", reason_str);
    Serial.flush();
}

// Helper for Atomic Buffer Logging to Serial (Prevents line fragmentation/scrambling)
static void log_rx_packet_and_stats(uint32_t current_seq, float sensor_val, uint64_t timestamp_ms,
                                     uint16_t payload_bytes, uint16_t frame_bytes, uint16_t uart_bytes_received,
                                     uint32_t total_recv, uint32_t lost_count, uint32_t newly_lost_gap) {
    (void) timestamp_ms;
    char log_buf[1024];
    size_t pos = 0;

    // Check if packet loss was just detected (due to CRC error, signal loss, or power cut)
    if (newly_lost_gap > 0) {
        pos += snprintf(log_buf + pos, sizeof(log_buf) - pos,
                        "\n⚠️ [PHÁT HIỆN MẤT GÓI TIN!] Mất %u gói tin! (Dự kiến: #%u -> #%u, Thực tế nhận: #%u)\n",
                        (unsigned int)newly_lost_gap, (unsigned int)(current_seq - newly_lost_gap),
                        (unsigned int)(current_seq - 1), (unsigned int)current_seq);
    }

    uint32_t total_expected = total_recv + lost_count;
    float loss_rate = (total_expected > 0) ? ((float)lost_count / (float)total_expected * 100.0f) : 0.0f;

    pos += snprintf(log_buf + pos, sizeof(log_buf) - pos,
                    "\n==================================================\n"
                    "[RX EVENT #%u] Giải mã thành công gói tin từ RS485!\n"
                    "   < Sensor ID (Sequence) : %u\n"
                    "   < Giá trị Cảm biến     : %.2f degC\n"
                    "   < Số byte payload      : %u bytes\n"
                    "   < Số byte frame thực   : %u bytes\n"
                    "   < Số byte UART đọc được: %u bytes\n"
                    "   ----------------------------------------------\n"
                    "   [THỐNG KÊ RỚT GÓI TIN - PACKET LOSS STATS]:\n"
                    "      - Tổng gói đã nhận thành công : %u gói\n"
                    "      - Tổng số gói bị rớt (Mất)   : %u gói\n"
                    "      - Tỷ lệ Mất Gói (Loss Rate)  : %.2f %%\n"
                    "==================================================\n",
                    (unsigned int)total_recv, (unsigned int)current_seq,
                    sensor_val,
                    (unsigned int)payload_bytes, (unsigned int)frame_bytes, (unsigned int)uart_bytes_received,
                    (unsigned int)total_recv, (unsigned int)lost_count, loss_rate);

    Serial.print(log_buf);
    Serial.flush();
}

// FreeRTOS Task Function - Pure Receiver Node with Dual Functionality (Reset button & Power-Loss tracking)
static void vTaskReceiverRunner(void *pvParameters) {
    (void) pvParameters;

    pinMode(0, INPUT_PULLUP); // BOOT button (GPIO 0)

    Preferences prefs;
    prefs.begin("lora_rx", false);

    esp_reset_reason_t rst_reason = esp_reset_reason();

    bool has_saved_state = prefs.getBool("valid", false);
    uint32_t rx_total_received = prefs.getUInt("total_recv", 0);
    uint32_t rx_last_seq = prefs.getUInt("last_seq", 0);
    uint32_t rx_lost_count = prefs.getUInt("lost_count", 0);

    // CHỨC NĂNG 1: Nếu người dùng bấm nút RESET (EXT/Software) hoặc giữ nút BOOT -> Xóa bộ nhớ reset về 0!
    if (rst_reason == ESP_RST_EXT || rst_reason == ESP_RST_SW || digitalRead(0) == LOW) {
        reset_stats_to_zero(prefs, rx_total_received, rx_lost_count, rx_last_seq, has_saved_state,
                            "Bấm nút RESET thiết bị / BOOT button");
    }

    Serial.println("==================================================");
    Serial.println("   [FreeRTOS Task] BKIT RS485 Receiver Node       ");
    Serial.println("   Listening for incoming packets & Packet Loss... ");
    if (has_saved_state) {
        Serial.printf("   [Flash NVS] CHỨC NĂNG 2: Khôi phục mốc trước ngắt nguồn: Gói cuối=#%u | Đã nhận=%u | Đã rớt=%u\n",
                      (unsigned int)rx_last_seq, (unsigned int)rx_total_received, (unsigned int)rx_lost_count);
    } else {
        Serial.println("   [Flash NVS] CHỨC NĂNG 1: Trạng thái ban đầu (0 gói nhận / 0 gói rớt).");
    }
    Serial.println("   (Mẹo: Bấm nút BOOT trên board hoặc gõ 'r' trên Serial Monitor để xóa về 0)");
    Serial.println("==================================================");
    Serial.flush();

    for (;;) {
        // Manual reset options via Serial 'r' or BOOT button
        if (Serial.available()) {
            char c = Serial.read();
            if (c == 'r' || c == 'R') {
                reset_stats_to_zero(prefs, rx_total_received, rx_lost_count, rx_last_seq, has_saved_state, "Lệnh 'r' từ Serial");
            }
        }
        if (digitalRead(0) == LOW) {
            vTaskDelay(pdMS_TO_TICKS(50));
            if (digitalRead(0) == LOW) {
                reset_stats_to_zero(prefs, rx_total_received, rx_lost_count, rx_last_seq, has_saved_state, "Nhấn nút BOOT (GPIO0)");
                while (digitalRead(0) == LOW) vTaskDelay(pdMS_TO_TICKS(20));
            }
        }

        sensor_data_t rx_reading;
        if (bkit_receive_message(&rx_reading)) {
            uint32_t current_seq = rx_reading.sensor_id;
            uint32_t newly_lost_gap = 0;

            // CHỨC NĂNG 2: Mất nguồn / Mất sóng / Lỗi CRC -> Đếm số gói rớt khi có lại tín hiệu
            if (has_saved_state) {
                if (current_seq > rx_last_seq + 1) {
                    newly_lost_gap = current_seq - (rx_last_seq + 1);
                    rx_lost_count += newly_lost_gap;
                    rx_total_received++;
                } else if (current_seq < rx_last_seq || (current_seq == 1 && rx_last_seq > 1)) {
                    // TX Sender Node was restarted to #1 -> Start new session
                    reset_stats_to_zero(prefs, rx_total_received, rx_lost_count, rx_last_seq, has_saved_state,
                                        "Bên Gửi (TX) đã được Reset về gói #1");
                    rx_total_received = 1;
                    has_saved_state = true;
                } else {
                    rx_total_received++;
                }
            } else {
                has_saved_state = true;
                rx_total_received = 1;
                rx_lost_count = 0;
            }

            rx_last_seq = current_seq;

            // Persist state to Flash NVS so unplugging power won't lose sequence checkpoint
            prefs.putUInt("last_seq", rx_last_seq);
            prefs.putUInt("lost_count", rx_lost_count);
            prefs.putUInt("total_recv", rx_total_received);
            prefs.putBool("valid", true);

            // Push telemetry data to IoT Server Task Queue for publishing to Core IoT server
            iot_telemetry_data_t iot_data;
            iot_data.sequence_id = current_seq;
            iot_data.sensor_value = rx_reading.sensor_value;
            iot_data.node_timestamp_ms = rx_reading.timestamp;
            iot_data.total_received = rx_total_received;
            iot_data.lost_count = rx_lost_count;
            iot_data.newly_lost_gap = newly_lost_gap;
            iot_data.payload_bytes = rx_reading.payload_bytes;
            iot_data.frame_bytes = rx_reading.frame_bytes;
            iot_data.uart_bytes_received = rx_reading.uart_bytes_received;
            task_server_iot_enqueue(&iot_data);

            // Log received packet and updated packet loss statistics atomically
            log_rx_packet_and_stats(current_seq, rx_reading.sensor_value, rx_reading.timestamp,
                                    rx_reading.payload_bytes, rx_reading.frame_bytes, rx_reading.uart_bytes_received,
                                    rx_total_received, rx_lost_count, newly_lost_gap);
        }

        // Non-blocking FreeRTOS delay per poll cycle
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void task_receiver_init(void) {
    // Create FreeRTOS task with 4096 bytes stack and priority 2
    xTaskCreate(
        vTaskReceiverRunner, // Task function
        "ReceiverTask",      // Name of task
        4096,                // Stack size
        NULL,                // Parameter
        2,                   // Priority
        NULL                 // Task handle
    );
}
