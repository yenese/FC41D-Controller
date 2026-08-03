#ifndef UART_H
#define UART_H

#include "stm32h7xx_hal.h"
#include "../queue/queue.h"

typedef struct {
    UART_HandleTypeDef *huart;
    queue_t       	   *rx_queue;
    uint8_t             rx_byte;
} uart_t;

void uartInit(uart_t *self, UART_HandleTypeDef *huart, queue_t *rx);

void uartSendBytes(uart_t *self, const uint8_t *data, uint16_t len);

#endif
