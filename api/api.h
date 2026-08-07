#ifndef API_H
#define API_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "../queue/queue.h"

#define AT_RX_MAX ((unsigned int)1600)
#define AT_RETRY_GAP_MS ((unsigned int)500)
#define FC41D_RESET_TIMEOUT ((unsigned int)2000)
#define AT_TCP_READ_LEN     ((unsigned int)1500)
#define AT_TCP_READ_LEN_STR "1500"
#define AT_TX_MAX      ((unsigned int)640)
#define AT_TX_DATA_MAX ((unsigned int)512)
#define FC41D_TCP_RETRY_WAIT  ((unsigned int)5000)
#define FC41D_UART_SYNC_TIMEOUT ((unsigned int)20)

typedef enum{
	COMMAND_TRANSMITTING,
	COMMAND_RESPONSE_RECEIVING,
	COMMAND_ATTEMPT_CONTROL,
	COMMAND_DELAY
}at_command_state_e;

typedef enum{
	FC41D_FAIL,
	FC41D_SUCCESS,
	FC41D_HARD_FAIL
}fc41d_return_type_e;

typedef struct{
	at_command_state_e	 state;
	unsigned char 		*tx_data;
	unsigned char 		*expected_response;
	unsigned int   	 	 attempt;
	unsigned int   	 	 tx_data_timer;

}at_command_t;

typedef enum{
	INIT_RST,
	INIT_ECHO,
	INIT_URC,
	INIT_READY
}init_state_e;

typedef enum{
	BLE_INIT,
	BLE_SET_NAME,
	BLE_SRV,
	BLE_CHAR,
	BLE_CHAR2,
	BLE_ADVPARAM,
	BLE_ADVSTART,
	BLE_SEND,
	BLE_READY
}ble_state_e;

typedef enum{
	WIFI_STOP,
	WIFI_QSTAAPINFO,
	WIFI_READY,
	WIFI_IDLE
}wifi_state_e;

typedef enum{
	TCP_OPEN,
	TCP_READY,
	TCP_READ,
	TCP_SEND,
	TCP_CLOSE,
	TCP_WAIT,
	TCP_IDLE
}tcp_state_e;

typedef enum{
	TRANSMIT_IDLE,
	TRANSMIT_BLE,
	TRANSMIT_TCP
}fc41d_transmit_channel;

typedef struct{

	void (* power_enable_cb)			(void * api_object);
	void (* power_disable_cb)			(void * api_object);
	void (* transmit_data_cb)			(void * called_by_object, void * api_object, const unsigned char * tx_data, unsigned int tx_data_length);
	void (* ble_connection_success_cb)	(void * called_by_object, void * api_object);
	void (* ble_connection_fail_cb)		(void * called_by_object, void * api_object);
	void (* wifi_connection_success_cb)	(void * called_by_object, void * api_object);
	void (* wifi_connection_fail_cb)	(void * called_by_object, void * api_object);
	void (* tcp_connection_success_cb)	(void * called_by_object, void * api_object);
	void (* tcp_connection_fail_cb)		(void * called_by_object, void * api_object);
	void (* received_data_cb)			(void * called_by_object, void * api_object, const unsigned char * rx_data, unsigned int rx_data_length, fc41d_transmit_channel channel);

}fc41d_callbacks_t;

typedef struct{
	fc41d_return_type_e 	state;
	at_command_t 			command;
	fc41d_callbacks_t 		*cb;
	fc41d_transmit_channel  channel;
	void 				   *called_by_object;
	queue_t 				rx_queue;
	unsigned char 			rx_buffer[AT_RX_MAX];
	unsigned int 			rx_length;
	unsigned int 			rx_timer;
	init_state_e 			init_state;
	ble_state_e 			ble_state;
	wifi_state_e 			wifi_state;
	tcp_state_e 			tcp_state;
	unsigned int 			rx_data_length;
	bool 					hard_reset;
	bool 					reset_notified;
	unsigned int 			reset_timer;
	unsigned int 			tcp_wait_timer;
	queue_t 				tx_queue;
	unsigned char 			tx_data[AT_TX_DATA_MAX];
	unsigned int 			tx_length;
	char 					tx_buffer[AT_TX_MAX];

}fc41d_main_object;

fc41d_return_type_e fc41d_api_create(void *called_by_object, fc41d_main_object *self, fc41d_callbacks_t *callback);
void fc41d_api_service_controller(fc41d_main_object *self);
void fc41d_1_ms_timer(fc41d_main_object *self);

#endif
