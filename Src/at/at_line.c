#include "at_line.h"

static void atLineFlush(at_line_t *self)
{
    if (self->len == 0u) { return; }

    self->buf[self->len] = '\0';

    uint16_t len = self->len;
    self->len    = 0u;

    if (self->on_line != NULL) { self->on_line(self->ctx, self->buf, len); }
}

void atLineInit(at_line_t *self, at_line_cb_t on_line, void *ctx)
{
    if (self == NULL) { return; }

    self->len        = 0u;
    self->silence_ms = 0u;
    self->on_line    = on_line;
    self->ctx        = ctx;
    self->buf[0]     = '\0';
}

void atLineFeed(at_line_t *self, const uint8_t *data, uint16_t n)
{
    if (self == NULL || data == NULL) { return; }

    for (uint16_t i = 0u; i < n; i++)
    {
        uint8_t b = data[i];

        self->silence_ms = 0u;

        if (b == '\r') { continue; }
        if (b == '\n') { atLineFlush(self); continue; }

        if (self->len >= (AT_LINE_MAX - 1u)) { atLineFlush(self); }

        self->buf[self->len++] = (char)b;
    }
}

void atLineTick(at_line_t *self)
{
    if (self == NULL) { return; }

    if (self->silence_ms < UINT16_MAX) { self->silence_ms++; }
}

void atLineTimeout(at_line_t *self)
{
    if (self == NULL) { return; }

    if (self->len > 0u && self->silence_ms > AT_LINE_GAP_MS) { atLineFlush(self); }
}
