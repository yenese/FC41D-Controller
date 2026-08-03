#ifndef APP_H
#define APP_H

#include "../mediator/fc41d.h"

void appInit(fc41d_t *fc);

void appTask(fc41d_t *fc);

bool appSend(fc41d_t *fc, const char *data, uint16_t len);

void appTick(void);

#endif
