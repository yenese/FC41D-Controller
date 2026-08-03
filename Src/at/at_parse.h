#ifndef AT_PARSE_H
#define AT_PARSE_H

#include "at_types.h"

typedef struct {

    at_src_e pending_data;

    at_src_e bare_src;
} at_parse_t;

void atParseInit(at_parse_t *self);

void atParseSetBareSrc(at_parse_t *self, at_src_e src);

at_event_t atParseLine(at_parse_t *self, const char *line, uint16_t len);

#endif
