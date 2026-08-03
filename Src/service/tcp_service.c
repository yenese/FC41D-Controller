#include "tcp_service.h"

void tcpStarting(service_t *self, const at_event_t *ev);
void tcpLost    (service_t *self, const at_event_t *ev);

void tcpIdle(service_t *self, const at_event_t *ev)
{
    (void)self; (void)ev;
}

void tcpStarting(service_t *self, const at_event_t *ev)
{
    if (ev->type == AT_EV_READY)
    {
        self->connected = true;
        serviceSetState(self, tcpReady);
    }
    else if (ev->type == AT_EV_LOST ||
             (ev->type == AT_EV_CMD_DONE && !ev->ok && ev->fatal))
    {
        self->connected = false;
        serviceSetState(self, tcpLost);
    }
}

void tcpReady(service_t *self, const at_event_t *ev)
{
    if (ev->type == AT_EV_LOST || ev->type == AT_EV_DISCONNECTED ||
        (ev->type == AT_EV_CMD_DONE && !ev->ok && ev->fatal))
    {
        self->connected = false;
        serviceSetState(self, tcpLost);
    }
}

void tcpLost(service_t *self, const at_event_t *ev)
{
    (void)self; (void)ev;
}

void tcpServiceCreate(tcp_service_t *self)
{
    if (self == NULL) { return; }

    serviceInit(&self->base, "TCP", tcpIdle);
}

void tcpServiceStart(tcp_service_t *self)
{
    if (self == NULL) { return; }

    self->base.connected = false;
    serviceSetState(&self->base, tcpStarting);
}

void tcpServiceStop(tcp_service_t *self)
{
    if (self == NULL) { return; }

    self->base.connected = false;
    serviceSetState(&self->base, tcpIdle);
}
