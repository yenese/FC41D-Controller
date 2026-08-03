#ifndef AT_H
#define AT_H

#include "at_types.h"
#include "at_line.h"
#include "at_parse.h"
#include "../hal/uart.h"
#include "../queue/queue.h"

typedef enum {
    AT_ST_IDLE = 0,
    AT_ST_TRANSMITTING,
    AT_ST_WAITING,
    AT_ST_ATTEMPT,
    AT_ST_N
} at_state_e;

typedef struct {
    char        cmd[AT_CMD_MAX];
    char        expected[AT_EXP_MAX];
    uint8_t     attempts;
    uint16_t    timeout_ms;
    at_src_e src;
    bool        optional;
} at_request_t;

typedef struct {
    uart_t          *uart;
    queue_t          rx;
    at_line_t        liner;
    at_parse_t       parser;

    at_request_t     queue[AT_CMD_Q_LEN];
    uint8_t          head;
    uint8_t          tail;
    uint8_t          count;

    at_request_t     current;
    at_state_e       state;
    uint8_t          attempt;
    uint16_t         timer;

    at_event_t       pending;
    bool             has_event;

    void           (*on_trace)(char dir, const char *text, uint16_t len);
} at_t;

void atInit(at_t *self, uart_t *uart);

bool atTask(at_t *self, at_event_t *out);

void atTick(at_t *self);

bool atSendCmd(at_t *self, at_src_e src, const char *cmd, const char *expected,
               uint8_t attempts, uint16_t timeout_ms, bool optional);

void atCancelPending(at_t *self, at_src_e src);

bool atSendData(at_t *self, at_src_e src, const char *data, uint16_t len);

void atSetDataOwner(at_t *self, at_src_e src);

bool atIsBusy(const at_t *self);

#endif
