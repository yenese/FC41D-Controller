#include "monitor.h"

#if MONITOR_ENABLED

#include "../app/app.h"
#include "../at/at_commands.h"

#include "stm32h7xx_nucleo.h"

#include <stdio.h>

void bleIdle    (service_t *self, const at_event_t *ev);
void bleStarting(service_t *self, const at_event_t *ev);
void bleReady   (service_t *self, const at_event_t *ev);
void wifiIdle    (service_t *self, const at_event_t *ev);
void wifiStarting(service_t *self, const at_event_t *ev);
void tcpStarting (service_t *self, const at_event_t *ev);

#define MONITOR_LINE_MAX  515u
#define MONITOR_ST_MS    1000u
#define MONITOR_PRIO        5u

static fc41d_t *s_fc;

static queue_t  s_rx;
static char     s_line[MONITOR_LINE_MAX];
static uint16_t s_len;

static uint32_t s_ms;
static uint32_t s_st_ms;

static srv_state_f s_ble_state;
static srv_state_f s_wifi_state;
static srv_state_f s_tcp_state;
static bool        s_ble_conn;
static bool        s_wifi_conn;
static bool        s_tcp_conn;

static const char *monitorSrcName(at_src_e src)
{
    switch (src)
    {
        case AT_SRC_SYSTEM: return "SYS";
        case AT_SRC_BLE:    return "BLE";
        case AT_SRC_WIFI:   return "WIFI";
        case AT_SRC_TCP:    return "TCP";
        default:            return "-";
    }
}

static void monitorTrace(char dir, const char *text, uint16_t len)
{
    printf("%c%c %.*s\r\n", dir, dir, (int)len, text);
}

static const char *monitorBlePhase(void)
{
    if (s_fc->ble.base.state == bleIdle)     { return "IDLE"; }
    if (s_fc->ble.base.state == bleStarting) { return "STARTING"; }
    if (s_fc->ble.base.state == bleReady)    { return "READY"; }

    return "LOST";
}

static const char *monitorWifiPhase(void)
{
    if (s_fc->wifi.base.state == wifiIdle)     { return "IDLE"; }
    if (s_fc->wifi.base.state == wifiStarting) { return "STARTING"; }
    if (s_fc->wifi.base.state == wifiReady)    { return "READY"; }

    return "LOST";
}

static const char *monitorTcpPhase(void)
{
    if (s_fc->tcp.base.state == tcpIdle)     { return "IDLE"; }
    if (s_fc->tcp.base.state == tcpStarting) { return "STARTING"; }
    if (s_fc->tcp.base.state == tcpReady)    { return "READY"; }

    return "LOST";
}

static void monitorPrintState(void)
{
    printf("$ST BLE=%s,%d WIFI=%s,%d TCP=%s,%d\r\n",
           monitorBlePhase (), s_fc->ble.base.connected  ? 1 : 0,
           monitorWifiPhase(), s_fc->wifi.base.connected ? 1 : 0,
           monitorTcpPhase (), s_fc->tcp.base.connected  ? 1 : 0);
}

static void monitorWatchState(void)
{
    bool changed = false;

    if (s_fc->ble.base.state != s_ble_state || s_fc->ble.base.connected != s_ble_conn)
    {
        printf("[BLE ] %s%s\r\n", monitorBlePhase(),
               s_fc->ble.base.connected ? " (BAGLI)" : "");
        changed = true;
    }

    if (s_fc->wifi.base.state != s_wifi_state || s_fc->wifi.base.connected != s_wifi_conn)
    {
        printf("[WIFI] %s\r\n", monitorWifiPhase());
        changed = true;
    }

    if (s_fc->tcp.base.state != s_tcp_state || s_fc->tcp.base.connected != s_tcp_conn)
    {
        printf("[TCP ] %s\r\n", monitorTcpPhase());
        changed = true;
    }

    if (!changed && (s_ms - s_st_ms < MONITOR_ST_MS)) { return; }

    s_ble_state  = s_fc->ble.base.state;
    s_wifi_state = s_fc->wifi.base.state;
    s_tcp_state  = s_fc->tcp.base.state;
    s_ble_conn   = s_fc->ble.base.connected;
    s_wifi_conn  = s_fc->wifi.base.connected;
    s_tcp_conn   = s_fc->tcp.base.connected;
    s_st_ms      = s_ms;

    monitorPrintState();
}

static void monitorSendLine(void)
{
    if ((s_line[0] == 'A' || s_line[0] == 'a') && (s_line[1] == 'T' || s_line[1] == 't'))
    {
        printf("[GONDER] AT: %s\r\n", s_line);
        (void)atSendCmd(&s_fc->at, AT_SRC_SYSTEM, s_line, "OK", 1u, AT_T_DEFAULT, true);
        return;
    }

    if (appSend(s_fc, s_line, s_len))
    {
        printf("[GONDER] %s <- %s\r\n", monitorSrcName(s_fc->transport), s_line);
    }
    else
    {
        printf("[GONDER] DUSTU (acik tasiyici yok)\r\n");
    }
}

static void monitorReadConsole(void)
{
    uint8_t b;

    while (queueReadData(&s_rx, &b, 1u) == 1u)
    {
        if (b == '\r' || b == '\n')
        {
            if (s_len > 0u)
            {
                s_line[s_len] = '\0';
                monitorSendLine();
                s_len = 0u;
            }
        }
        else if (s_len < MONITOR_LINE_MAX - 1u)
        {
            s_line[s_len++] = (char)b;
        }
        else
        {
            s_line[s_len] = '\0';
            monitorSendLine();
            s_len = 0u;
            s_line[s_len++] = (char)b;
        }
    }
}

void monitorInit(fc41d_t *fc)
{
    s_fc = fc;

    (void)queueInit(&s_rx);

    s_len   = 0u;
    s_ms    = 0u;
    s_st_ms = 0u;

    s_ble_state  = NULL;
    s_wifi_state = NULL;
    s_tcp_state  = NULL;
    s_ble_conn   = false;
    s_wifi_conn  = false;
    s_tcp_conn   = false;

    s_fc->at.on_trace = monitorTrace;

    HAL_NVIC_SetPriority(USART3_IRQn, MONITOR_PRIO, 0u);
    HAL_NVIC_EnableIRQ(USART3_IRQn);
    __HAL_UART_ENABLE_IT(&hcom_uart[COM1], UART_IT_RXNE);
}

void monitorTask(void)
{
    monitorReadConsole();
    monitorWatchState();
}

void monitorTick(void)
{
    s_ms++;
}

void monitorData(const char *data, uint16_t len, at_src_e src)
{
    printf("[VERI] %s <- %.*s\r\n", monitorSrcName(src), (int)len, data);
}

void USART3_IRQHandler(void)
{
    UART_HandleTypeDef *h = &hcom_uart[COM1];

    if (__HAL_UART_GET_FLAG(h, UART_FLAG_RXNE) != RESET)
    {
        uint8_t b = (uint8_t)(h->Instance->RDR & 0xFFu);
        (void)queueWriteData(&s_rx, &b, 1u);
    }

    if (__HAL_UART_GET_FLAG(h, UART_FLAG_ORE) != RESET)
    {
        __HAL_UART_CLEAR_OREFLAG(h);
    }
}

#endif
