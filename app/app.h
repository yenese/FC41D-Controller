#ifndef APP_H
#define APP_H

#include "../api/api.h"


void fc41d_app_init(void);
void fc41d_app_1_ms_timer(void);
void fc41d_app_polling(void);

void fc41d_app_rx_byte(unsigned char byte);
void fc41d_app_console_write(const unsigned char *data, uint16_t length);

#endif
