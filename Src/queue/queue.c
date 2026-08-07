#include "queue.h"

queue_return_type_e queueInit(queue_t *self)
{
    if (self == NULL) { return QUEUE_FAIL; }

    self->head = 0;
    self->tail = 0;

    return QUEUE_SUCCESS;
}

queue_return_type_e queueFlush(queue_t *self)
{
    if (self == NULL) { return QUEUE_FAIL; }

    self->tail = self->head;

    return QUEUE_SUCCESS;
}

queue_size_return_type_e queueIsEmpty(const queue_t *self)
{
    if (self == NULL || self->head == self->tail) { return QUEUE_IS_EMPTY; }

    return QUEUE_IS_NOT_EMPTY;
}

uint16_t queueUnreadCount(const queue_t *self)
{
    if (self == NULL) { return 0; }

    return (uint16_t)((self->head - self->tail + QUEUE_SIZE) % QUEUE_SIZE);
}

uint16_t queueWriteData(queue_t *self, const uint8_t *in_data, uint16_t in_data_length)
{
    if (self == NULL || in_data == NULL) { return 0; }

    uint16_t written = 0;
    while (written < in_data_length)
    {
        uint16_t next = (uint16_t)((self->head + 1) % QUEUE_SIZE);
        if (next == self->tail) { break; }

        self->buffer[self->head] = in_data[written];
        self->head = next;
        written++;
    }

    return written;
}

uint16_t queueReadLine(queue_t *self, uint8_t *out_buffer, uint16_t max_len)
{
    if (self == NULL || out_buffer == NULL || max_len == 0) return 0;

    uint16_t read_count = 0;

    while (self->head != self->tail && read_count < (max_len - 1))
    {
        char c = self->buffer[self->tail];
        self->tail = (uint16_t)((self->tail + 1) % QUEUE_SIZE);

        out_buffer[read_count] = c;
        read_count++;

        if (c == '\n') {
            break;
        }
    }

    out_buffer[read_count] = '\0';
    return read_count;
}

uint16_t queueReadData(queue_t *self, uint8_t *out_data, uint16_t out_data_length)
{
    if (self == NULL || out_data == NULL) { return 0; }

    uint16_t read = 0;
    while (read < out_data_length && self->head != self->tail)
    {
        out_data[read] = self->buffer[self->tail];
        self->tail = (uint16_t)((self->tail + 1) % QUEUE_SIZE);
        read++;
    }

    return read;
}
