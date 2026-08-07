#include "uart.h"
#include "../app/app.h"

#define UART_TX_TIMEOUT_MS 100u

static UART_HandleTypeDef *s_huart = NULL;
static uint8_t s_rx_byte;

void uartInit(UART_HandleTypeDef *huart)
{
    if (huart == NULL) { return; }

    s_huart = huart;

    HAL_UART_Receive_IT(s_huart, &s_rx_byte, 1);
}

void uartSendBytes(const uint8_t *data, uint16_t len)
{
    if (s_huart == NULL || data == NULL || len == 0) { return; }

    HAL_UART_Transmit(s_huart, data, len, UART_TX_TIMEOUT_MS);
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart != s_huart) { return; }

    fc41d_app_rx_byte(s_rx_byte);

    HAL_UART_Receive_IT(s_huart, &s_rx_byte, 1);
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart != s_huart) { return; }

    __HAL_UART_CLEAR_OREFLAG(huart);
    __HAL_UART_CLEAR_FEFLAG(huart);
    __HAL_UART_CLEAR_NEFLAG(huart);
    __HAL_UART_CLEAR_PEFLAG(huart);

    HAL_UART_Receive_IT(s_huart, &s_rx_byte, 1);
}
