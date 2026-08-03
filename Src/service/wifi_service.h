#ifndef WIFI_SERVICE_H
#define WIFI_SERVICE_H

#include "service.h"

typedef struct {
    service_t base;

} wifi_service_t;

void wifiServiceCreate(wifi_service_t *self);
void wifiServiceStart(wifi_service_t *self);
void wifiReady(service_t *self, const at_event_t *ev);
void wifiLost (service_t *self, const at_event_t *ev);

#endif
