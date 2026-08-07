#ifndef UART_H
#define UART_H

#include "stm32h7xx_hal.h"
#include <stdint.h>
#include <stddef.h>

void uartInit(UART_HandleTypeDef *huart);
void uartSendBytes(const uint8_t *data, uint16_t len);

#endif
