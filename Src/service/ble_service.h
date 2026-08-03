#ifndef BLE_SERVICE_H
#define BLE_SERVICE_H

#include "service.h"

typedef struct {
    service_t base;

    bool      advertising;
} ble_service_t;

void bleServiceCreate(ble_service_t *self);
void bleServiceStart(ble_service_t *self);
void bleLost(service_t *self, const at_event_t *ev);

#endif
