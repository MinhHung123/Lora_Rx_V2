#include <Arduino.h>
#include "bkit_app.h"
#include "bkit_hw_uart.h"
#include "task_receiver.h"
#include "task_server_iot.h"

void setup() {
    Serial.begin(9600);
    delay(1000);

    Serial.println("==================================================");
    Serial.println("   BKIT-COM Protocol over RS485 MAX3485          ");
    Serial.println("   Receiver Node (ESP32 Dev Module) - FreeRTOS   ");
    Serial.println("==================================================");

    // Initialize BKIT App & Hardware RS485 (TX: GPIO25, RX: GPIO19, DE/RE: GPIO26)
    if (bkit_app_init(9600, RS485_TX_PIN, RS485_RX_PIN, RS485_DE_RE_PIN)) {
        Serial.printf("[BKIT-COM] RS485 Hardware initialized on TX: GPIO%d, RX: GPIO%d, DE/RE: GPIO%d\n", 
                      RS485_TX_PIN, RS485_RX_PIN, RS485_DE_RE_PIN);
    } else {
        Serial.println("[BKIT-COM] ERROR initializing RS485 Hardware layer!");
    }

    // Initialize FreeRTOS IoT Server Task (Core IoT Publisher)
    task_server_iot_init();

    // Initialize FreeRTOS Receiver Task using xTaskCreate
    task_receiver_init();
}

void loop() {
    // FreeRTOS pattern: Delete loop task so nothing runs inside loop()
    vTaskDelete(NULL);
}