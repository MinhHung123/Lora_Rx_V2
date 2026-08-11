#include "bkit_hw_uart.h"
#include <Arduino.h>

static HardwareSerial rs485_serial(2);
static bool is_initialized = false;
static int s_en_pin = RS485_DE_RE_PIN;

bool hw_init(uint32_t baud_rate, int tx_pin, int rx_pin, int en_pin) {
    s_en_pin = en_pin;
    
    // Configure RS485 DE/RE directional control pin
    if (s_en_pin >= 0) {
        pinMode(s_en_pin, OUTPUT);
        digitalWrite(s_en_pin, LOW); // Default to RX mode (listen)
    }

    rs485_serial.begin(baud_rate, SERIAL_8N1, rx_pin, tx_pin);
    rs485_serial.flush();
    is_initialized = true;
    return true;
}

bool hw_send_byte(uint8_t data) {
    return hw_send_bytes(&data, 1);
}

bool hw_send_bytes(const uint8_t* buffer, size_t length) {
    if (!is_initialized || buffer == NULL || length == 0) return false;

    // Switch MAX3485 to TX mode
    if (s_en_pin >= 0) {
        digitalWrite(s_en_pin, HIGH);
        delayMicroseconds(50);
    }

    size_t written = rs485_serial.write(buffer, length);
    rs485_serial.flush(); // Wait until all bytes have been physically transmitted

    // Return MAX3485 to RX mode
    if (s_en_pin >= 0) {
        delayMicroseconds(50);
        digitalWrite(s_en_pin, LOW);
    }

    return (written == length);
}

bool hw_receive_byte(uint8_t* data) {
    if (!is_initialized || data == NULL) return false;
    if (rs485_serial.available()) {
        int c = rs485_serial.read();
        if (c != -1) {
            *data = (uint8_t)c;
            return true;
        }
    }
    return false;
}

size_t hw_available(void) {
    if (!is_initialized) return 0;
    return rs485_serial.available();
}
