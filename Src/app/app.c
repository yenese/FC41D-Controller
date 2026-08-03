#include "app.h"
#include "../monitor/monitor.h"
#include "stm32h7xx_nucleo.h"

#include <string.h>

#define PING_PERIOD_MS  10000u
#define PING_TEXT  "PING"

static uint32_t s_ms;
static uint32_t s_ping_ms;

static void appOnData(const char *data, uint16_t len, at_src_e src)
{
    monitorData(data, len, src);

    if      (strncmp(data, "ledoff", 6u) == 0) { BSP_LED_Off(LED_GREEN); }
    else if (strncmp(data, "ledon",  5u) == 0) { BSP_LED_On (LED_GREEN); }
}

void appInit(fc41d_t *fc)
{
    fc->on_data = appOnData;

    s_ms      = 0u;
    s_ping_ms = 0u;
}

void appTask(fc41d_t *fc)
{
    if (fc->wifi.base.state != wifiReady)
    {
        if (fc->tcp.base.state != tcpIdle) { fc41dTcpStop(fc); }
        return;
    }

    if (fc->ble.base.connected)
    {
        if (fc->tcp.base.state != tcpIdle) { fc41dTcpStop(fc); }
        return;
    }

    if (fc->tcp.base.state == tcpIdle)
    {
        fc41dTcpStart(fc);
        s_ping_ms = s_ms;
        return;
    }

    if (fc->tcp.base.state == tcpReady && (s_ms - s_ping_ms >= PING_PERIOD_MS))
    {
        appSend(fc, PING_TEXT, 4u);
        s_ping_ms = s_ms;
    }
}

bool appSend(fc41d_t *fc, const char *data, uint16_t len)
{
    if (fc->transport == AT_SRC_NONE) { return false; }

    return atSendData(&fc->at, fc->transport, data, len);
}

void appTick(void) { s_ms++; }
