#include "fc41d.h"
#include "../at/at_commands.h"

#define BLE_RETRY_MS     5000u
#define WIFI_RETRY_MS    5000u
#define TCP_RETRY_MS     3000u
#define TCP_SILENCE_MS  20000u

void fc41dBleStart(fc41d_t *self)
{
    if (self == NULL) { return; }

    atCancelPending(&self->at, AT_SRC_BLE);
    bleServiceStart(&self->ble);
    self->ble_try_ms = self->ms;

    atSendCmd(&self->at, AT_SRC_BLE, AT_BLE_INIT,     "OK", 3u, AT_T_DEFAULT, false);
    atSendCmd(&self->at, AT_SRC_BLE, AT_BLE_NAME,     "OK", 3u, AT_T_DEFAULT, false);
    atSendCmd(&self->at, AT_SRC_BLE, AT_BLE_SRV,      "OK", 3u, AT_T_DEFAULT, false);
    atSendCmd(&self->at, AT_SRC_BLE, AT_BLE_CHAR,     "OK", 3u, AT_T_DEFAULT, false);
    atSendCmd(&self->at, AT_SRC_BLE, AT_BLE_CHAR2,    "OK", 3u, AT_T_DEFAULT, false);
    atSendCmd(&self->at, AT_SRC_BLE, AT_BLE_ADVPARAM, "OK", 3u, AT_T_DEFAULT, false);
    atSendCmd(&self->at, AT_SRC_BLE, AT_BLE_ADVSTART, "OK", 3u, AT_T_DEFAULT, false);
}

void fc41dWifiStart(fc41d_t *self)
{
    if (self == NULL) { return; }

    atCancelPending(&self->at, AT_SRC_WIFI);
    wifiServiceStart(&self->wifi);
    self->wifi_try_ms = self->ms;

    atSendCmd(&self->at, AT_SRC_WIFI, AT_WIFI_STOP,    "OK", 1u, AT_T_DEFAULT, true);
    atSendCmd(&self->at, AT_SRC_WIFI, AT_WIFI_SCAN,    "OK", 3u, AT_T_SCAN,    false);
    atSendCmd(&self->at, AT_SRC_WIFI, AT_WIFI_CONNECT, "OK", 3u, AT_T_DEFAULT, false);
}

void fc41dTcpStart(fc41d_t *self)
{
    if (self == NULL) { return; }

    tcpServiceStart(&self->tcp);
    self->tcp_try_ms = self->ms;
    self->tcp_rx_ms  = self->ms;

    atSendCmd(&self->at, AT_SRC_TCP, AT_TCP_OPEN, "OK", 1u, AT_T_DEFAULT, false);
}

void fc41dTcpStop(fc41d_t *self)
{
    if (self == NULL) { return; }

    atCancelPending(&self->at, AT_SRC_TCP);

    atSendCmd(&self->at, AT_SRC_TCP, AT_TCP_CLOSE, "OK", 1u, AT_T_DEFAULT, true);

    tcpServiceStop(&self->tcp);
}

void fc41dUpdateService(fc41d_t *self, const at_event_t *ev)
{
    service_t *s;

    switch (ev->src)
    {
        case AT_SRC_BLE:  s = &self->ble.base;  break;
        case AT_SRC_WIFI: s = &self->wifi.base; break;
        case AT_SRC_TCP:  s = &self->tcp.base;  break;
        default:          return;
    }

    s->state(s, ev);

    if (ev->type == AT_EV_DATA)
    {
        if (ev->src == AT_SRC_TCP) { self->tcp_rx_ms = self->ms; }
        if (self->on_data) { self->on_data(ev->text, ev->len, ev->src); }
    }

    if      (self->ble.base.connected) { self->transport = AT_SRC_BLE;  }
    else if (self->tcp.base.connected) { self->transport = AT_SRC_TCP;  }
    else                               { self->transport = AT_SRC_NONE; }

    atSetDataOwner(&self->at, self->transport);
}

void fc41dInit(fc41d_t *self, UART_HandleTypeDef *huart)
{
    if (self == NULL) { return; }

    bleServiceCreate(&self->ble);
    wifiServiceCreate(&self->wifi);
    tcpServiceCreate(&self->tcp);

    self->transport   = AT_SRC_NONE;
    self->ms          = 0u;
    self->ble_try_ms  = 0u;
    self->wifi_try_ms = 0u;
    self->tcp_try_ms  = 0u;
    self->tcp_rx_ms   = 0u;
    self->on_data     = NULL;

    atInit(&self->at, &self->uart);
    uartInit(&self->uart, huart, &self->at.rx);
}

void fc41dStart(fc41d_t *self)
{
    if (self == NULL) { return; }

    atSendCmd(&self->at, AT_SRC_SYSTEM, AT_SYS_RESET,    "OK",  1u, AT_T_DEFAULT, false);
    atSendCmd(&self->at, AT_SRC_SYSTEM, AT_SYS_PING,     "OK", 12u, AT_T_DEFAULT, false);
    atSendCmd(&self->at, AT_SRC_SYSTEM, AT_SYS_ECHO_OFF, "OK",  3u, AT_T_DEFAULT, false);
    atSendCmd(&self->at, AT_SRC_SYSTEM, AT_SYS_URC_ON,   "OK",  3u, AT_T_DEFAULT, false);

    fc41dBleStart(self);
    fc41dWifiStart(self);
}

void fc41dTask(fc41d_t *self)
{
    if (self == NULL) { return; }

    at_event_t ev;

    if (atTask(&self->at, &ev)) { fc41dUpdateService(self, &ev); }

    if (self->ble.base.state == bleLost &&
        (self->ms - self->ble_try_ms) >= BLE_RETRY_MS)
    {
        fc41dBleStart(self);
    }

    if (self->wifi.base.state == wifiLost &&
        (self->ms - self->wifi_try_ms) >= WIFI_RETRY_MS)
    {
        fc41dWifiStart(self);
    }

    if (self->tcp.base.state == tcpLost &&
        (self->ms - self->tcp_try_ms) >= TCP_RETRY_MS)
    {
        fc41dTcpStop(self);
    }

    if (self->tcp.base.state == tcpReady &&
        (self->ms - self->tcp_rx_ms) >= TCP_SILENCE_MS)
    {
        fc41dTcpStop(self);
    }
}

void fc41dTick(fc41d_t *self)
{
    if (self == NULL) { return; }

    self->ms++;
    atTick(&self->at);
}
