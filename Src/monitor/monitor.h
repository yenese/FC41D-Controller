#ifndef MONITOR_H
#define MONITOR_H

#include <stdint.h>

#include "../mediator/fc41d.h"

#define MONITOR_ENABLED  1

#if MONITOR_ENABLED

void monitorInit(fc41d_t *fc);

void monitorTask(void);

void monitorTick(void);

void monitorData(const char *data, uint16_t len, at_src_e src);

#else

#define monitorInit(fc)              ((void)(fc))
#define monitorTask()                ((void)0)
#define monitorTick()                ((void)0)
#define monitorData(data, len, src)  ((void)(data), (void)(len), (void)(src))

#endif

#endif
