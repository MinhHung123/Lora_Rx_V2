#ifndef BKIT_HW_UART_H
#define BKIT_HW_UART_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

// RS485 Pin Configuration (MAX3485)
#define RS485_RX_PIN    19  // MAX3485 RO -> ESP32 RX2
#define RS485_TX_PIN    25  // ESP32 TX2 -> MAX3485 DI
#define RS485_DE_RE_PIN 26  // MAX3485 DE and /RE tied together
#define RS485_EN_PIN    RS485_DE_RE_PIN

#ifdef __cplusplus
extern "C" {
#endif

bool hw_init(uint32_t baud_rate, int tx_pin, int rx_pin, int en_pin);
bool hw_send_byte(uint8_t data);
bool hw_send_bytes(const uint8_t* buffer, size_t length);
bool hw_receive_byte(uint8_t* data);
size_t hw_available(void);

#ifdef __cplusplus
}
#endif

#endif // BKIT_HW_UART_H
