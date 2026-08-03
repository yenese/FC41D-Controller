#ifndef TCP_SERVICE_H
#define TCP_SERVICE_H

#include "service.h"

typedef struct {
    service_t base;

} tcp_service_t;

void tcpServiceCreate(tcp_service_t *self);
void tcpServiceStart(tcp_service_t *self);
void tcpServiceStop(tcp_service_t *self);
void tcpIdle (service_t *self, const at_event_t *ev);
void tcpReady(service_t *self, const at_event_t *ev);
void tcpLost (service_t *self, const at_event_t *ev);

#endif
