#include "wifi_service.h"

void wifiIdle    (service_t *self, const at_event_t *ev);
void wifiStarting(service_t *self, const at_event_t *ev);

void wifiIdle(service_t *self, const at_event_t *ev)
{
    (void)self; (void)ev;
}

void wifiStarting(service_t *self, const at_event_t *ev)
{
    if (ev->type == AT_EV_READY)
    {
        self->connected = true;
        serviceSetState(self, wifiReady);
    }
    else if (ev->type == AT_EV_LOST)
    {
        self->connected = false;
        serviceSetState(self, wifiLost);
    }
    else if (ev->type == AT_EV_CMD_DONE && !ev->ok && ev->fatal)
    {
        self->connected = false;
        serviceSetState(self, wifiLost);
    }
}

void wifiReady(service_t *self, const at_event_t *ev)
{
    if (ev->type == AT_EV_LOST ||
        (ev->type == AT_EV_CMD_DONE && !ev->ok && ev->fatal))
    {
        self->connected = false;
        serviceSetState(self, wifiLost);
    }
}

void wifiLost(service_t *self, const at_event_t *ev)
{
    (void)self; (void)ev;
}

void wifiServiceCreate(wifi_service_t *self)
{
    if (self == NULL) { return; }

    serviceInit(&self->base, "WIFI", wifiIdle);
}

void wifiServiceStart(wifi_service_t *self)
{
    if (self == NULL) { return; }

    self->base.connected = false;
    serviceSetState(&self->base, wifiStarting);
}
