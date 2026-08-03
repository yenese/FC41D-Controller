#include "service.h"

void serviceInit(service_t *self, const char *name, srv_state_f state)
{
    if (self == NULL) { return; }

    self->name      = name;
    self->state     = state;
    self->connected = false;
}

void serviceSetState(service_t *self, srv_state_f next)
{
    if (self == NULL || next == NULL || self->state == next) { return; }

    self->state = next;
}
