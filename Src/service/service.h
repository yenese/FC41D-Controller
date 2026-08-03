#ifndef SERVICE_H
#define SERVICE_H

#include <stdint.h>
#include <stdbool.h>

#include "../at/at_types.h"

typedef struct service_t service_t;

typedef void (*srv_state_f)(service_t *self, const at_event_t *ev);

struct service_t {
    const char  *name;
    srv_state_f  state;
    bool         connected;
};

void serviceInit(service_t *self, const char *name, srv_state_f state);
void serviceSetState(service_t *self, srv_state_f next);

#endif
