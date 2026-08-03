#include "ble_service.h"
#include "../at/at_commands.h"

#include <string.h>


void bleReady(service_t *self, const at_event_t *ev);


void bleIdle(service_t *self, const at_event_t *ev)
{
    (void)self; (void)ev;
}

void bleStarting(service_t *self, const at_event_t *ev)
{
    if (ev->type != AT_EV_CMD_DONE) { return; }

    if (ev->ok && strcmp(ev->text, AT_BLE_ADVSTART) == 0)
    {
        ((ble_service_t *)self)->advertising = true;
        serviceSetState(self, bleReady);
    }
    else if (!ev->ok && ev->fatal)
    {
        ((ble_service_t *)self)->advertising = false;
        serviceSetState(self, bleLost);
    }
}

void bleReady(service_t *self, const at_event_t *ev)
{
    switch (ev->type)
    {
        case AT_EV_CONNECTED:
            self->connected = true;
            ((ble_service_t *)self)->advertising = false;
            break;

        case AT_EV_DISCONNECTED:
            self->connected = false;
            ((ble_service_t *)self)->advertising = true;
            break;

        case AT_EV_CMD_DONE:
            if (!ev->ok && ev->fatal)
            {
                self->connected = false;
                ((ble_service_t *)self)->advertising = false;
                serviceSetState(self, bleLost);
            }
            break;

        default: break;
    }
}

void bleLost(service_t *self, const at_event_t *ev)
{
    (void)self; (void)ev;
}

void bleServiceCreate(ble_service_t *self)
{
    if (self == NULL) { return; }

    serviceInit(&self->base, "BLE", bleIdle);
    self->advertising = false;
}

void bleServiceStart(ble_service_t *self)
{
    if (self == NULL) { return; }

    self->base.connected = false;
    self->advertising    = false;
    serviceSetState(&self->base, bleStarting);
}
