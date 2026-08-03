#include "at_parse.h"

#include <string.h>
#include <stdlib.h>

static at_event_t makeEvent(at_src_e src, at_event_e type, int32_t code)
{
    at_event_t ev;
    ev.type   = type;
    ev.src = src;
    ev.ok     = false;
    ev.fatal  = false;
    ev.code   = code;
    ev.text   = NULL;
    ev.len    = 0u;
    return ev;
}

static at_event_t makeText(at_src_e src, at_event_e type, const char *text, uint16_t len)
{
    at_event_t ev = makeEvent(src, type, AT_NO_CODE);
    ev.text = text;
    ev.len  = len;
    return ev;
}

static uint16_t countCommas(const char *s)
{
    uint16_t n = 0u;
    for (const char *p = s; *p != '\0'; p++) { if (*p == ',') { n++; } }
    return n;
}

static int32_t lastField(const char *line)
{
    const char *comma = strrchr(line, ',');
    if (comma == NULL) { return AT_NO_CODE; }
    return (int32_t)strtol(comma + 1, NULL, 10);
}

void atParseInit(at_parse_t *self)
{
    if (self == NULL) { return; }

    self->pending_data = AT_SRC_NONE;
    self->bare_src  = AT_SRC_NONE;
}

void atParseSetBareSrc(at_parse_t *self, at_src_e src)
{
    if (self == NULL) { return; }

    self->bare_src = src;
}

at_event_t atParseLine(at_parse_t *self, const char *line, uint16_t len)
{
    if (self == NULL || line == NULL) { return makeEvent(AT_SRC_NONE, AT_EV_RAW, AT_NO_CODE); }

    if (self->pending_data != AT_SRC_NONE)
    {
        at_src_e src = self->pending_data;
        self->pending_data = AT_SRC_NONE;
        return makeText(src, AT_EV_DATA, line, len);
    }

    if (strstr(line, "+QSTASTAT") != NULL)
    {
        if (strstr(line, "GOT_IP") != NULL) { return makeEvent(AT_SRC_WIFI, AT_EV_READY, AT_NO_CODE); }
        if (strstr(line, "DISCONNECT") != NULL || strstr(line, "NO_AP") != NULL)
        {
            return makeEvent(AT_SRC_WIFI, AT_EV_LOST, AT_NO_CODE);
        }

        return makeText(AT_SRC_WIFI, AT_EV_RAW, line, len);
    }

    if (strstr(line, "+QBLESTAT") != NULL)
    {
        if (strstr(line, "DISCONNECT") != NULL) { return makeEvent(AT_SRC_BLE, AT_EV_DISCONNECTED, AT_NO_CODE); }
        if (strstr(line, "CONNECT")    != NULL) { return makeEvent(AT_SRC_BLE, AT_EV_CONNECTED,    AT_NO_CODE); }
        return makeText(AT_SRC_BLE, AT_EV_RAW, line, len);
    }

    if (strstr(line, "+QBLERECV") != NULL)
    {
        self->pending_data = AT_SRC_BLE;
        return makeText(AT_SRC_BLE, AT_EV_RAW, line, len);
    }

    if (strstr(line, "+QIOPEN") != NULL)
    {
        int32_t err = lastField(line);
        if (err == AT_NO_CODE) { return makeText(AT_SRC_TCP, AT_EV_RAW, line, len); }
        if (err == 0)          { return makeEvent(AT_SRC_TCP, AT_EV_READY, 0); }
        return makeEvent(AT_SRC_TCP, AT_EV_LOST, err);
    }

    if (strstr(line, "+QIURC") != NULL)
    {
        if (strstr(line, "closed") != NULL)
        {
            return makeEvent(AT_SRC_TCP, AT_EV_DISCONNECTED, lastField(line));
        }
        if (strstr(line, "recv") != NULL)
        {

            if (countCommas(line) >= 2u) { self->pending_data = AT_SRC_TCP; }
            return makeText(AT_SRC_TCP, AT_EV_RAW, line, len);
        }
        return makeText(AT_SRC_TCP, AT_EV_RAW, line, len);
    }

    if (self->bare_src != AT_SRC_NONE && len > 0u && line[0] != '+' &&
        strcmp(line, "OK") != 0 && strstr(line, "ERROR") == NULL)
    {
        return makeText(self->bare_src, AT_EV_DATA, line, len);
    }

    return makeText(AT_SRC_NONE, AT_EV_RAW, line, len);
}
