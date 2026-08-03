#ifndef FC41D_H
#define FC41D_H

#include "../at/at.h"
#include "../service/ble_service.h"
#include "../service/wifi_service.h"
#include "../service/tcp_service.h"

typedef struct {
    uart_t          uart;
    at_t            at;
    ble_service_t   ble;
    wifi_service_t  wifi;
    tcp_service_t   tcp;

    at_src_e        transport;

    uint32_t        ms;
    uint32_t        ble_try_ms;
    uint32_t        wifi_try_ms;
    uint32_t        tcp_try_ms;
    uint32_t        tcp_rx_ms;

    void          (*on_data)(const char *data, uint16_t len, at_src_e src);
} fc41d_t;

void fc41dBleStart (fc41d_t *self);
void fc41dWifiStart(fc41d_t *self);
void fc41dTcpStart (fc41d_t *self);
void fc41dTcpStop  (fc41d_t *self);
void fc41dUpdateService(fc41d_t *self, const at_event_t *ev);
void fc41dInit(fc41d_t *self, UART_HandleTypeDef *huart);
void fc41dStart(fc41d_t *self);
void fc41dTask(fc41d_t *self);
void fc41dTick   (fc41d_t *self);

#endif
