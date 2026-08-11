#ifndef TASK_RECEIVER_H
#define TASK_RECEIVER_H

#include <Arduino.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize FreeRTOS Task for RS485 Reception & Packet Loss Tracking
 */
void task_receiver_init(void);

#ifdef __cplusplus
}
#endif

#endif // TASK_RECEIVER_H
