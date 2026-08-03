#include "at.h"
#include "at_commands.h"

#include <stdio.h>
#include <string.h>

#define AT_CMD_GAP_MS    300u
#define AT_RETRY_GAP_MS  500u

#define AT_CHUNK          64u

static char s_scratch[AT_CMD_MAX];

static void atEmit(at_t *self, const at_event_t *ev)
{
    self->pending   = *ev;
    self->has_event = true;
}

static void atFlushSrc(at_t *self, at_src_e src)
{
    uint8_t r = self->head;
    uint8_t w = self->head;
    uint8_t kept = 0u;

    for (uint8_t i = 0u; i < self->count; i++)
    {
        if (self->queue[r].src != src)
        {
            if (w != r) { self->queue[w] = self->queue[r]; }
            w = (uint8_t)((w + 1u) % AT_CMD_Q_LEN);
            kept++;
        }
        r = (uint8_t)((r + 1u) % AT_CMD_Q_LEN);
    }

    self->count = kept;
    self->tail  = w;
}

static void atFinish(at_t *self, bool ok)
{
    self->state = AT_ST_IDLE;
    self->timer = 0u;

    bool fatal = false;

    if (!ok && !self->current.optional)
    {

        atFlushSrc(self, self->current.src);
        fatal = true;
    }

    at_event_t ev;
    ev.type   = AT_EV_CMD_DONE;
    ev.src = self->current.src;
    ev.ok     = ok;
    ev.fatal  = fatal;
    ev.code   = AT_NO_CODE;
    ev.text   = self->current.cmd;
    ev.len    = (uint16_t)strlen(self->current.cmd);

    atEmit(self, &ev);
}

static void atOnLine(void *ctx, const char *line, uint16_t len)
{
    at_t *self = (at_t *)ctx;

    if (self->on_trace != NULL) { self->on_trace('<', line, len); }

    if (self->state == AT_ST_WAITING)
    {
        if (strstr(line, "ERROR") != NULL)
        {
            self->timer = 0u;
            self->state = AT_ST_ATTEMPT;
            return;
        }
        if (self->current.expected[0] != '\0' &&
            strstr(line, self->current.expected) != NULL)
        {
            atFinish(self, true);
            return;
        }
    }

    at_event_t ev = atParseLine(&self->parser, line, len);
    atEmit(self, &ev);
}

static void atStIdle(at_t *self)
{
    if (self->count == 0u) { return; }
    if (self->timer < AT_CMD_GAP_MS) { return; }

    self->current = self->queue[self->head];
    self->head    = (uint8_t)((self->head + 1u) % AT_CMD_Q_LEN);
    self->count--;

    self->attempt = 0u;
    self->state   = AT_ST_TRANSMITTING;
}

static void atStTransmit(at_t *self)
{
    if (self->on_trace != NULL)
    {
        self->on_trace('>', self->current.cmd, (uint16_t)strlen(self->current.cmd));
    }

    uartSendBytes(self->uart, (const uint8_t *)self->current.cmd,
                  (uint16_t)strlen(self->current.cmd));
    uartSendBytes(self->uart, (const uint8_t *)"\r\n", 2u);

    self->attempt++;
    self->timer = 0u;
    self->state = AT_ST_WAITING;
}

static void atStWaiting(at_t *self)
{
    if (self->timer >= self->current.timeout_ms)
    {
        self->timer = 0u;
        self->state = AT_ST_ATTEMPT;
    }
}

static void atStAttempt(at_t *self)
{
    if (self->timer < AT_RETRY_GAP_MS) { return; }

    if (self->attempt < self->current.attempts) { self->state = AT_ST_TRANSMITTING; }
    else                                        { atFinish(self, false); }
}

typedef void (*at_state_f)(at_t *self);

static const at_state_f AT_STATE_TABLE[AT_ST_N] = {
    atStIdle,
    atStTransmit,
    atStWaiting,
    atStAttempt,
};

_Static_assert(sizeof(AT_STATE_TABLE) / sizeof(AT_STATE_TABLE[0]) == (size_t)AT_ST_N,
               "durum tablosu eksik: her durum icin bir eylem olmali");

void atInit(at_t *self, uart_t *uart)
{
    if (self == NULL || uart == NULL) { return; }

    queueInit(&self->rx);

    self->uart  = uart;
    self->head  = 0u;
    self->tail  = 0u;
    self->count = 0u;

    self->state     = AT_ST_IDLE;
    self->attempt   = 0u;
    self->timer     = 0u;
    self->has_event = false;
    self->on_trace  = NULL;

    self->current.cmd[0]      = '\0';
    self->current.expected[0] = '\0';
    self->current.src         = AT_SRC_NONE;
    self->current.optional    = false;

    atLineInit(&self->liner, atOnLine, self);
    atParseInit(&self->parser);
}

bool atTask(at_t *self, at_event_t *out)
{
    if (self == NULL || self->uart == NULL || out == NULL) { return false; }

    self->has_event = false;

    AT_STATE_TABLE[self->state](self);

    uint8_t b;
    while (!self->has_event && queueReadData(&self->rx, &b, 1u) == 1u)
    {
        atLineFeed(&self->liner, &b, 1u);
    }

    if (!self->has_event) { atLineTimeout(&self->liner); }

    if (!self->has_event) { return false; }

    *out = self->pending;
    return true;
}

void atTick(at_t *self)
{
    if (self == NULL) { return; }

    if (self->timer < UINT16_MAX) { self->timer++; }

    atLineTick(&self->liner);
}

bool atSendCmd(at_t *self, at_src_e src, const char *cmd, const char *expected,
               uint8_t attempts, uint16_t timeout_ms, bool optional)
{
    if (self == NULL || cmd == NULL) { return false; }

    if (self->count >= AT_CMD_Q_LEN) { return false; }

    at_request_t *slot = &self->queue[self->tail];

    strncpy(slot->cmd, cmd, AT_CMD_MAX - 1u);
    slot->cmd[AT_CMD_MAX - 1u] = '\0';

    slot->expected[0] = '\0';
    if (expected != NULL)
    {
        strncpy(slot->expected, expected, AT_EXP_MAX - 1u);
        slot->expected[AT_EXP_MAX - 1u] = '\0';
    }

    slot->attempts   = (attempts == 0u) ? 1u : attempts;
    slot->timeout_ms = timeout_ms;
    slot->src        = src;
    slot->optional   = optional;

    self->tail = (uint8_t)((self->tail + 1u) % AT_CMD_Q_LEN);
    self->count++;

    return true;
}

void atCancelPending(at_t *self, at_src_e src)
{
    if (self == NULL) { return; }

    atFlushSrc(self, src);
}

static bool bleNeedsHex(const char *d, uint16_t len)
{
    for (uint16_t i = 0u; i < len; i++)
    {
        unsigned char c = (unsigned char)d[i];

        if (c == ',' || c == ';' || c == '=' || c == '"' || c == '\\') { return true; }
        if (c < 0x20u || c > 0x7Eu) { return true; }
    }
    return false;
}

static bool bleSend(at_t *self, const char *data, uint16_t len)
{
    const char *prefix = "AT+QBLEGATTSNTFY=" BLE_CHAR_UUID ",";
    size_t      plen   = strlen(prefix);

    if (!bleNeedsHex(data, len))
    {

        if (plen + len + 1u > AT_CMD_MAX)
        {
                        return false;
        }
        (void)snprintf(s_scratch, AT_CMD_MAX, "%s%.*s", prefix, (int)len, data);
        return atSendCmd(self, AT_SRC_BLE, s_scratch, "OK", 1u, AT_T_DEFAULT, false);
    }

    int head = snprintf(s_scratch, AT_CMD_MAX, "%s%u,", prefix, (unsigned)len);
    if (head < 0 || (size_t)head + (2u * (size_t)len) + 1u > AT_CMD_MAX)
    {
                return false;
    }

    static const char HEX[] = "0123456789abcdef";
    size_t w = (size_t)head;
    for (uint16_t i = 0u; i < len; i++)
    {
        unsigned char c = (unsigned char)data[i];
        s_scratch[w++] = HEX[(c >> 4) & 0x0Fu];
        s_scratch[w++] = HEX[c & 0x0Fu];
    }
    s_scratch[w] = '\0';

    return atSendCmd(self, AT_SRC_BLE, s_scratch, "OK", 1u, AT_T_DEFAULT, false);
}

static bool tcpSend(at_t *self, const char *data, uint16_t len)
{

    int n = snprintf(s_scratch, AT_CMD_MAX, "AT+QISEND=" TCP_SOCK ",%u,\"%.*s\n\"",
                     (unsigned)(len + 1u), (int)len, data);

    if (n < 0 || (size_t)n >= AT_CMD_MAX)
    {
                return false;
    }

    return atSendCmd(self, AT_SRC_TCP, s_scratch, "OK", 1u, AT_T_DEFAULT, false);
}

bool atSendData(at_t *self, at_src_e src, const char *data, uint16_t len)
{
    if (self == NULL || data == NULL || len == 0u) { return false; }

    if (src == AT_SRC_BLE) { return bleSend(self, data, len); }
    if (src == AT_SRC_TCP) { return tcpSend(self, data, len); }

    return false;
}

void atSetDataOwner(at_t *self, at_src_e src)
{
    if (self == NULL) { return; }

    atParseSetBareSrc(&self->parser, src);
}

bool atIsBusy(const at_t *self)
{
    if (self == NULL) { return false; }

    return (self->state != AT_ST_IDLE) || (self->count > 0u);
}
