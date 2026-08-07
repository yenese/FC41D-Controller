#ifndef QUEUE_H
#define QUEUE_H

#include <stdint.h>
#include <stddef.h>

#define QUEUE_SIZE 2048u

typedef enum {
    QUEUE_FAIL,
    QUEUE_SUCCESS
} queue_return_type_e;

typedef enum {
    QUEUE_IS_NOT_EMPTY,
    QUEUE_IS_EMPTY
} queue_size_return_type_e;

typedef struct {
    volatile uint16_t head;
    volatile uint16_t tail;
    uint8_t           buffer[QUEUE_SIZE];
}queue_t;

queue_return_type_e queueInit(queue_t *self);
queue_return_type_e queueFlush(queue_t *self);
queue_size_return_type_e queueIsEmpty(const queue_t *self);
uint16_t queueUnreadCount(const queue_t *self);
uint16_t queueWriteData(queue_t *self, const uint8_t *in_data, uint16_t in_data_length);
uint16_t queueReadLine(queue_t *self, uint8_t *out_buffer, uint16_t max_len);
uint16_t queueReadData(queue_t *self, uint8_t *out_data, uint16_t out_data_length);

#endif
