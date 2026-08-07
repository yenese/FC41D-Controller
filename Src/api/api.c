#include "api.h"
#include <string.h>
#include <stdio.h>
#include "api_config.h"

static fc41d_return_type_e at_command_manager(fc41d_main_object *self,
		const char *tx_data, const char *expected_response,
		unsigned int attempt, unsigned int timeout);
static void fc41d_init_controller(fc41d_main_object *self);
static void fc41d_ble_connection_controller(fc41d_main_object *self);
static void fc41d_wifi_connection_controller(fc41d_main_object *self);
static void fc41d_tcp_connection_controller(fc41d_main_object *self);
static void fc41d_receive_handler(fc41d_main_object *self, char *line);
static void fc41d_transmit_data_handler(fc41d_main_object *self);
static void fc41d_hard_reset(fc41d_main_object *self);
static int string_to_int_converter(const char *string);

/* ------------------------------------------------GLOBAL FUNCTIONS----------------------------------------------------------------- */

fc41d_return_type_e fc41d_api_create(void *called_by_object,
		fc41d_main_object *self, fc41d_callbacks_t *callback) {

	if (!called_by_object || !self || !callback) {
		return FC41D_FAIL;
	}

	self->called_by_object = called_by_object;
	self->cb = (fc41d_callbacks_t*) callback;

	self->cb->power_enable_cb(self);

	self->command.state = COMMAND_TRANSMITTING;
	self->command.attempt = 0;
	self->init_state = INIT_RST;
	self->ble_state = BLE_INIT;
	self->wifi_state = WIFI_STOP;
	self->tcp_state = TCP_OPEN;
	self->channel = TRANSMIT_IDLE;
	self->hard_reset = false;
	self->reset_notified = false;
	self->rx_length = 0;
	self->rx_timer = 0;
	self->tx_length = 0;
	self->tcp_wait_timer = 0;

	queueInit(&self->rx_queue);
	queueInit(&self->tx_queue);

	return FC41D_SUCCESS;
}

void fc41d_api_service_controller(fc41d_main_object *self) {

	if (!self) {
		return;
	}

	if (self->hard_reset) {
		fc41d_hard_reset(self);
		return;
	}

	if (self->init_state != INIT_READY) {
		fc41d_init_controller(self);
		return;
	}

	if (self->ble_state != BLE_READY) {
		fc41d_ble_connection_controller(self);
		return;
	}

	if (self->wifi_state != WIFI_READY && self->wifi_state != WIFI_IDLE) {
		fc41d_wifi_connection_controller(self);
		return;
	}

	if (self->tcp_state == TCP_WAIT) {
		fc41d_tcp_connection_controller(self);
	} else if (self->tcp_state != TCP_READY && self->tcp_state != TCP_IDLE
			&& self->wifi_state == WIFI_READY) {
		fc41d_tcp_connection_controller(self);
		return;
	}

	if (queueIsEmpty(&self->rx_queue) == QUEUE_IS_NOT_EMPTY
			&& self->rx_timer > FC41D_UART_SYNC_TIMEOUT) {

		self->rx_length = queueReadLine(&self->rx_queue, self->rx_buffer,
				(uint16_t) sizeof(self->rx_buffer));

		fc41d_receive_handler(self, (char*) self->rx_buffer);
	}

	fc41d_transmit_data_handler(self);
}

void fc41d_1_ms_timer(fc41d_main_object *self) {

	if (!self) {
		return;
	}

	self->command.tx_data_timer++;

	self->rx_timer++;

	if (self->hard_reset) {
		self->reset_timer++;
	}

	if (self->tcp_state == TCP_WAIT) {
		self->tcp_wait_timer++;
	}
}

/* ------------------------------------------------PRIVATE FUNCTIONS----------------------------------------------------------------- */

static fc41d_return_type_e at_command_manager(fc41d_main_object *self,
		const char *tx_data, const char *expected_response,
		unsigned int attempt, unsigned int timeout) {

	if (!self || !tx_data || !expected_response || attempt == 0
			|| timeout == 0) {
		return FC41D_HARD_FAIL;
	}

	switch (self->command.state) {

	case COMMAND_TRANSMITTING:
		self->command.tx_data_timer = 0;
		self->command.tx_data = (unsigned char*) tx_data;
		self->command.expected_response = (unsigned char*) expected_response;
		self->command.attempt++;
		self->command.state = COMMAND_RESPONSE_RECEIVING;

		self->cb->transmit_data_cb(self->called_by_object, self,
				(const unsigned char*) tx_data, (unsigned int) strlen(tx_data));
		break;

	case COMMAND_RESPONSE_RECEIVING:

		if (self->command.tx_data != (unsigned char*) tx_data) {
			self->rx_length = 0;
			self->command.attempt = 0;
			self->command.state = COMMAND_TRANSMITTING;
			break;
		}

		if (queueIsEmpty(&self->rx_queue) == QUEUE_IS_NOT_EMPTY
				&& self->command.tx_data_timer <= timeout
				&& self->rx_timer > FC41D_UART_SYNC_TIMEOUT) {


			unsigned int line_start = self->rx_length;

			self->rx_length += queueReadLine(&self->rx_queue,
					&self->rx_buffer[self->rx_length],
					(uint16_t) (sizeof(self->rx_buffer) - self->rx_length));

			char *line = (char*) &self->rx_buffer[line_start];

			if (line[0] == '+') {
				fc41d_receive_handler(self, line);
			}


			if (strstr((char*) self->rx_buffer, expected_response)) {
				self->rx_length = 0;
				self->command.attempt = 0;
				self->command.state = COMMAND_TRANSMITTING;
				return FC41D_SUCCESS;
			} else if (strstr((char*) self->rx_buffer, "ERROR")) {
				self->rx_length = 0;
				self->command.state = COMMAND_ATTEMPT_CONTROL;
			}
		}

		else if (self->command.tx_data_timer > timeout) {
			self->rx_length = 0;
			self->command.state = COMMAND_ATTEMPT_CONTROL;
		}

		break;

	case COMMAND_ATTEMPT_CONTROL:
		self->command.tx_data_timer = 0;
		self->command.state = COMMAND_DELAY;

		if (self->command.attempt >= attempt) {
			self->command.attempt = 0;
			return FC41D_HARD_FAIL;
		}

		break;

	case COMMAND_DELAY:
		if (self->command.tx_data_timer >= AT_RETRY_GAP_MS) {
			self->command.state = COMMAND_TRANSMITTING;
		}
		break;

	default:
		self->command.state = COMMAND_TRANSMITTING;
		break;
	}

	return FC41D_FAIL;
}

static void fc41d_receive_handler(fc41d_main_object *self, char *line) {

	if (!self || !line) {
		return;
	}

	if (line[0] == '\0' || line[0] == '\r' || line[0] == '\n') {
		return;
	}

	if (strstr(line, "+QIURC: \"recv\"")) {
		self->tcp_state = TCP_READ;
	}

	else if (strstr(line, "+QIURC: \"closed\"")) {

		if (self->channel == TRANSMIT_BLE) {
			self->tcp_state = TCP_IDLE;
		} else {
			self->tcp_state = TCP_OPEN;
		}

		self->cb->tcp_connection_fail_cb(self->called_by_object, self);
	}

	else if (strstr(line, "+QSTASTAT:SCAN_NO_AP")) {

		if (self->tcp_state != TCP_IDLE) {
			self->tcp_state = TCP_CLOSE;

		}
		self->wifi_state = WIFI_STOP;
		self->cb->wifi_connection_fail_cb(self->called_by_object, self);
	}

	else if (strstr(line, "+QBLESTAT:DISCONNECTED")) {
		self->channel = TRANSMIT_IDLE;

		if (self->tcp_state == TCP_IDLE) {
			self->tcp_state = TCP_OPEN;
		}

		self->cb->ble_connection_fail_cb(self->called_by_object, self);
	}

	else if (strstr(line, "+QBLESTAT:CONNECTED")) {
		self->channel = TRANSMIT_BLE;

		if (self->tcp_state != TCP_IDLE) {
			self->tcp_state = TCP_CLOSE;
		}

		self->cb->ble_connection_success_cb(self->called_by_object, self);
	}

	/* '+' ile baslamayan satir = telefonun BLE'den yolladigi veri. */
	else if (line[0] != '+') {
		self->cb->received_data_cb(self->called_by_object, self,
				(unsigned char*) line, (unsigned int) strlen(line),
				TRANSMIT_BLE);
	}

	/* Tanimadigim '+URC': hicbir sey yapma, satir zaten kuyruktan cikti. */
}

static void fc41d_transmit_data_handler(fc41d_main_object *self) {

	if (!self) {
		return;
	}
	if (self->channel == TRANSMIT_IDLE) {
		return;
	}
	if (queueIsEmpty(&self->tx_queue) == QUEUE_IS_EMPTY) {
		return;
	}

	self->tx_length = queueReadData(&self->tx_queue, self->tx_data,
			(uint16_t) (sizeof(self->tx_data) - 1));

	self->tx_data[self->tx_length] = '\0';

	if (self->channel == TRANSMIT_BLE) {
		self->ble_state = BLE_SEND;
	} else {
		self->tcp_state = TCP_SEND;
	}
}

static void fc41d_hard_reset(fc41d_main_object *self) {

	if (!self) {
		return;
	}

	self->cb->power_disable_cb(self);

	if (!self->reset_notified) {
		self->reset_notified = true;

		self->cb->ble_connection_fail_cb(self->called_by_object, self);
		self->cb->wifi_connection_fail_cb(self->called_by_object, self);
		self->cb->tcp_connection_fail_cb(self->called_by_object, self);
	}

	if (self->reset_timer > FC41D_RESET_TIMEOUT) {

		self->reset_timer = 0;
		self->cb->power_enable_cb(self);

		self->hard_reset = false;
		self->reset_notified = false;
		self->init_state = INIT_RST;
		self->ble_state = BLE_INIT;
		self->wifi_state = WIFI_STOP;
		self->tcp_state = TCP_OPEN;
		self->channel = TRANSMIT_IDLE;
		self->command.state = COMMAND_TRANSMITTING;
		self->command.attempt = 0;
		self->rx_length = 0;
		self->rx_timer = 0;
		self->tx_length = 0;
		self->tcp_wait_timer = 0;

		queueInit(&self->rx_queue);
		queueInit(&self->tx_queue);
	}
}

static void fc41d_init_controller(fc41d_main_object *self) {

	if (!self) {
		return;
	}

	switch (self->init_state) {

	case INIT_RST: {
		fc41d_return_type_e f_return = at_command_manager(self, "AT+QRST\r\n",
				"ready", 3, 5000);

		if (f_return == FC41D_SUCCESS) {
			queueInit(&self->rx_queue);
			queueInit(&self->tx_queue);
			self->rx_length = 0;
			self->rx_buffer[0] = '\0';
			self->tx_length = 0;
			self->channel = TRANSMIT_IDLE;

			self->init_state = INIT_ECHO;
		} else if (f_return == FC41D_HARD_FAIL) {
			self->hard_reset = true;
		}
		break;
	}

	case INIT_ECHO: {
		fc41d_return_type_e f_return = at_command_manager(self, "AT+QECHO=0\r\n",
				"OK", 3, 300);

		if (f_return == FC41D_SUCCESS) {
			self->init_state = INIT_URC;
		} else if (f_return == FC41D_HARD_FAIL) {
			self->hard_reset = true;
		}
		break;
	}

	case INIT_URC: {
		fc41d_return_type_e f_return = at_command_manager(self,
				"AT+QURCCFG=1\r\n", "OK", 3, 300);

		if (f_return == FC41D_SUCCESS) {
			self->init_state = INIT_READY;
		} else if (f_return == FC41D_HARD_FAIL) {
			self->hard_reset = true;
		}
		break;
	}

	case INIT_READY:
		break;
	}
}

static void fc41d_ble_connection_controller(fc41d_main_object *self) {

	if (!self) {
		return;
	}

	switch (self->ble_state) {

	case BLE_INIT: {
		fc41d_return_type_e f_return = at_command_manager(self,
				"AT+QBLEINIT=2\r\n", "OK", 3, 300);

		if (f_return == FC41D_SUCCESS) {
			self->ble_state = BLE_SET_NAME;
		} else if (f_return == FC41D_HARD_FAIL) {
			self->hard_reset = true;
		}
		break;
	}

	case BLE_SET_NAME: {
		fc41d_return_type_e f_return = at_command_manager(self,
				"AT+QBLENAME=" BLE_NAME "\r\n", "OK", 3, 300);

		if (f_return == FC41D_SUCCESS) {
			self->ble_state = BLE_SRV;
		} else if (f_return == FC41D_HARD_FAIL) {
			self->hard_reset = true;
		}
		break;
	}

	case BLE_SRV: {
		fc41d_return_type_e f_return = at_command_manager(self,
				"AT+QBLEGATTSSRV=" BLE_SRV_UUID "\r\n", "OK", 3, 300);

		if (f_return == FC41D_SUCCESS) {
			self->ble_state = BLE_CHAR;
		} else if (f_return == FC41D_HARD_FAIL) {
			self->hard_reset = true;
		}
		break;
	}

	case BLE_CHAR: {
		fc41d_return_type_e f_return = at_command_manager(self,
				"AT+QBLEGATTSCHAR=" BLE_CHAR_UUID "\r\n", "OK", 3, 300);

		if (f_return == FC41D_SUCCESS) {
			self->ble_state = BLE_CHAR2;
		} else if (f_return == FC41D_HARD_FAIL) {
			self->hard_reset = true;
		}
		break;
	}

	case BLE_CHAR2: {
		fc41d_return_type_e f_return = at_command_manager(self,
				"AT+QBLEGATTSCHAR=" BLE_CHAR2_UUID "\r\n", "OK", 3, 300);

		if (f_return == FC41D_SUCCESS) {
			self->ble_state = BLE_ADVPARAM;
		} else if (f_return == FC41D_HARD_FAIL) {
			self->hard_reset = true;
		}
		break;
	}

	case BLE_ADVPARAM: {
		fc41d_return_type_e f_return = at_command_manager(self,
				"AT+QBLEADVPARAM=" BLE_ADV_PARAM "\r\n", "OK", 3, 300);

		if (f_return == FC41D_SUCCESS) {
			self->ble_state = BLE_ADVSTART;
		} else if (f_return == FC41D_HARD_FAIL) {
			self->hard_reset = true;
		}
		break;
	}

	case BLE_ADVSTART: {
		fc41d_return_type_e f_return = at_command_manager(self,
				"AT+QBLEADVSTART\r\n", "OK", 3, 300);

		if (f_return == FC41D_SUCCESS) {
			self->ble_state = BLE_READY;
		} else if (f_return == FC41D_HARD_FAIL) {
			self->hard_reset = true;
		}
		break;
	}

	case BLE_SEND: {
		snprintf(self->tx_buffer, sizeof(self->tx_buffer),
				"AT+QBLEGATTSNTFY=" BLE_CHAR_UUID ",%s\r\n", self->tx_data);

		fc41d_return_type_e f_return = at_command_manager(self, self->tx_buffer,
				"OK", 3, 1000);

		if (f_return == FC41D_SUCCESS) {
			self->ble_state = BLE_READY;
		} else if (f_return == FC41D_HARD_FAIL) {
			self->ble_state = BLE_READY;
		}
		break;
	}

	case BLE_READY:
		break;
	}
}

static void fc41d_wifi_connection_controller(fc41d_main_object *self) {

	if (!self) {
		return;
	}

	switch (self->wifi_state) {

	case WIFI_STOP: {
		fc41d_return_type_e f_return = at_command_manager(self,
				"AT+QSTASTOP\r\n", "OK", 3, 300);

		if (f_return == FC41D_SUCCESS) {
			self->wifi_state = WIFI_QSTAAPINFO;
		} else if (f_return == FC41D_HARD_FAIL) {
			self->wifi_state = WIFI_IDLE;
			self->cb->wifi_connection_fail_cb(self->called_by_object, self);
		}
		break;
	}

	case WIFI_QSTAAPINFO: {
		fc41d_return_type_e f_return = at_command_manager(self,
				"AT+QSTAAPINFO=" WIFI_SSID "," WIFI_PASS "\r\n",
				"+QSTASTAT:GOT_IP", 3, 10000);

		if (f_return == FC41D_SUCCESS) {
			self->wifi_state = WIFI_READY;
			self->cb->wifi_connection_success_cb(self->called_by_object, self);
		} else if (f_return == FC41D_HARD_FAIL) {
			self->wifi_state = WIFI_IDLE;
			self->cb->wifi_connection_fail_cb(self->called_by_object, self);
		}
		break;
	}

	case WIFI_READY:
		break;

	case WIFI_IDLE:
		break;
	}
}

static void fc41d_tcp_connection_controller(fc41d_main_object *self) {

	if (!self) {
		return;
	}

	switch (self->tcp_state) {

	case TCP_OPEN: {
		fc41d_return_type_e f_return =
				at_command_manager(self,
						"AT+QIOPEN=" TCP_SOCK ",\"TCP\",\"" TCP_HOST "\"," TCP_PORT ",0,0\r\n",
						"+QIOPEN: " TCP_SOCK ",0", 3, 10000);

		if (f_return == FC41D_SUCCESS) {
			self->tcp_state = TCP_READY;
			if (self->channel != TRANSMIT_BLE
					&& self->channel == TRANSMIT_IDLE) {
				self->channel = TRANSMIT_TCP;
			}
			self->cb->tcp_connection_success_cb(self->called_by_object, self);
		}

		else if (f_return == FC41D_HARD_FAIL) {
			self->tcp_state = TCP_WAIT;
		}
		break;
	}

	case TCP_READ: {
		fc41d_return_type_e f_return = at_command_manager(self,
				"AT+QIRD=" TCP_SOCK "," AT_TCP_READ_LEN_STR "\r\n", "OK", 3,
				3000);

		if (f_return == FC41D_SUCCESS) {
			self->tcp_state = TCP_READY;

			//gelen data---> +QIRD: 8"DATA" OK şeklinde
			char *header = strstr((char*) self->rx_buffer, "+QIRD: ");
			char *data = header ? strstr(header, "\n") : NULL;

			if (data) {
				self->rx_data_length = (unsigned int) string_to_int_converter(
						header);

				self->cb->received_data_cb(self->called_by_object, self,
						(const unsigned char*) data + 1, self->rx_data_length,
						TRANSMIT_TCP);

				if (self->rx_data_length >= AT_TCP_READ_LEN) {
					self->tcp_state = TCP_READ;
				}
			}
		} else if (f_return == FC41D_HARD_FAIL) {
			self->tcp_state = TCP_CLOSE;
		}
		break;
	}

	case TCP_SEND: {
		snprintf(self->tx_buffer, sizeof(self->tx_buffer),
				"AT+QISEND=" TCP_SOCK ",%u,\"%s\"\r\n", self->tx_length,
				self->tx_data);

		fc41d_return_type_e f_return = at_command_manager(self, self->tx_buffer,
				"OK", 3, 300);

		if (f_return == FC41D_SUCCESS) {
			self->tcp_state = TCP_READY;
		} else if (f_return == FC41D_HARD_FAIL) {
			self->tcp_state = TCP_READY;
		}
		break;
	}

	case TCP_CLOSE: {
		fc41d_return_type_e f_return = at_command_manager(self,
				"AT+QICLOSE=" TCP_SOCK "\r\n", "OK", 3, 300);

		if (f_return == FC41D_SUCCESS || f_return == FC41D_HARD_FAIL) {    //eger tcp kapalıysa tcpclose error donecegi icin iki durum da kabul edildi.
			if (self->channel == TRANSMIT_BLE) {
				self->tcp_state = TCP_IDLE;
			} else {
				self->tcp_wait_timer = 0;
				self->tcp_state = TCP_WAIT;
				self->cb->tcp_connection_fail_cb(self->called_by_object, self);
			}
		}
		break;
	}

	case TCP_WAIT:
		if (self->tcp_wait_timer >= FC41D_TCP_RETRY_WAIT) {
			self->tcp_wait_timer = 0;
			self->tcp_state = TCP_OPEN;
		}
		break;

	case TCP_IDLE:
		break;

	case TCP_READY:
		break;
	}
}

/* ------------------------------------------------HELPER FUNCTIONS----------------------------------------------------------------- */

static int string_to_int_converter(const char *string) {
	int result = 0;
	int flag = 0;

	while (*string) {
		if (*string >= '0' && *string <= '9') {
			result = result * 10 + (*string - '0');
			flag = 1;
		} else {
			if (flag == 1) {
				break;
			}
		}
		string++;
	}

	return result;
}
