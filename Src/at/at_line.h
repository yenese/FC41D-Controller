#ifndef AT_LINE_H
#define AT_LINE_H

#include "at_types.h"

#define AT_LINE_GAP_MS  30u

typedef void (*at_line_cb_t)(void *ctx, const char *line, uint16_t len);

typedef struct {
    char         buf[AT_LINE_MAX];
    uint16_t     len;
    uint16_t     silence_ms;
    at_line_cb_t on_line;
    void        *ctx;
} at_line_t;

void atLineInit(at_line_t *self, at_line_cb_t on_line, void *ctx);

void atLineFeed(at_line_t *self, const uint8_t *data, uint16_t n);

void atLineTick(at_line_t *self);

void atLineTimeout(at_line_t *self);

#endif
