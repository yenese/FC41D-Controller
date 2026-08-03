#include "uart.h"

#define UART_TX_TIMEOUT_MS 100u

static uart_t *s_uart = NULL;

void uartInit(uart_t *self, UART_HandleTypeDef *huart, queue_t *rx)
{
    if (self == NULL || huart == NULL || rx == NULL) { return; }

    self->huart   = huart;
    self->rx_queue	= rx;
    self->rx_byte = 0;

    s_uart = self;

    HAL_UART_Receive_IT(self->huart, &self->rx_byte, 1);
}

void uartSendBytes(uart_t *self, const uint8_t *data, uint16_t len)
{
    if (self == NULL || data == NULL || len == 0) { return; }

    HAL_UART_Transmit(self->huart, data, len, UART_TX_TIMEOUT_MS);
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (s_uart == NULL || huart != s_uart->huart) { return; }

    queueWriteData(s_uart->rx_queue, &s_uart->rx_byte, 1);
    HAL_UART_Receive_IT(s_uart->huart, &s_uart->rx_byte, 1);
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (s_uart == NULL || huart != s_uart->huart) { return; }

    __HAL_UART_CLEAR_OREFLAG(huart);
    __HAL_UART_CLEAR_FEFLAG(huart);
    __HAL_UART_CLEAR_NEFLAG(huart);
    __HAL_UART_CLEAR_PEFLAG(huart);

    HAL_UART_Receive_IT(s_uart->huart, &s_uart->rx_byte, 1);
}
