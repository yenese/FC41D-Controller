#ifndef AT_TYPES_H
#define AT_TYPES_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define AT_LINE_MAX   544u

#define AT_CMD_MAX   1152u

#define AT_EXP_MAX     24u

#define AT_CMD_Q_LEN   16u

typedef enum {
    AT_SRC_NONE = 0,
    AT_SRC_SYSTEM,
    AT_SRC_BLE,
    AT_SRC_WIFI,
    AT_SRC_TCP,
    AT_SRC_N
} at_src_e;

typedef enum {
    AT_EV_CMD_DONE = 0,
    AT_EV_CONNECTED,
    AT_EV_DISCONNECTED,
    AT_EV_READY,
    AT_EV_LOST,
    AT_EV_DATA,
    AT_EV_RAW,
    AT_EV_N
} at_event_e;

typedef struct {
    at_event_e   type;
    at_src_e  src;
    bool         ok;
    bool         fatal;
    int32_t      code;
    const char  *text;
    uint16_t     len;
} at_event_t;

#define AT_NO_CODE  (-1)

typedef void (*at_event_cb_t)(void *listener, const at_event_t *ev);

#endif
