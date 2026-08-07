#include "app.h"
#include "../hal/uart.h"
#include "main.h"
#include <string.h>
#include <stdio.h>

typedef enum{
	CONNECTION_FAIL,
	CONNECTION_SUCCESS
}fc41d_app_flag_type_e;

typedef struct{
	fc41d_app_flag_type_e ble;
	fc41d_app_flag_type_e wifi;
	fc41d_app_flag_type_e tcp;
}fc41d_app_flag_t;

typedef struct{
	fc41d_main_object  _api;
	queue_t            queue;
	fc41d_app_flag_t   flag;
}fc41d_app_t;

/* ------------------------------------------------------------------------------------------------------------------------------- */
static void power_enable_fp             (void *api_object);
static void power_disable_fp            (void *api_object);
static void transmit_data_fp            (void *called_by_object, void *api_object, const unsigned char *tx_data, unsigned int tx_data_length);
static void ble_connection_success_fp   (void *called_by_object, void *api_object);
static void ble_connection_fail_fp      (void *called_by_object, void *api_object);
static void wifi_connection_success_fp  (void *called_by_object, void *api_object);
static void wifi_connection_fail_fp     (void *called_by_object, void *api_object);
static void tcp_connection_success_fp   (void *called_by_object, void *api_object);
static void tcp_connection_fail_fp      (void *called_by_object, void *api_object);
static void received_data_fp            (void *called_by_object, void *api_object, const unsigned char *rx_data, unsigned int rx_data_length, fc41d_transmit_channel channel);

static const char *channel_name         (fc41d_transmit_channel channel);
/* ------------------------------------------------------------------------------------------------------------------------------- */

static fc41d_callbacks_t _fc41d_cb =
{
        &power_enable_fp,
        &power_disable_fp,
        &transmit_data_fp,
        &ble_connection_success_fp,
        &ble_connection_fail_fp,
        &wifi_connection_success_fp,
        &wifi_connection_fail_fp,
        &tcp_connection_success_fp,
        &tcp_connection_fail_fp,
        &received_data_fp
};

static fc41d_app_t g_app;

static bool power_is_on = false;

/* ----------------------> GLOBAL FUNCTION START <---------------------- */

void fc41d_app_init(void)
{
    queueInit(&g_app.queue);

    fc41d_api_create(&g_app, &g_app._api, &_fc41d_cb);
}

void fc41d_app_1_ms_timer(void)
{
    fc41d_1_ms_timer(&g_app._api);

}

void fc41d_app_polling(void)
{
    fc41d_api_service_controller(&g_app._api);

}


void fc41d_app_rx_byte(unsigned char byte)
{
    if (byte != 0)
    {
        queueWriteData(&g_app._api.rx_queue, &byte, 1);
    }

    g_app._api.rx_timer = 0;
}

void fc41d_app_console_write(const unsigned char *data, uint16_t length)
{
    queueWriteData(&g_app._api.tx_queue, data, length);
}

/* -----------------------> GLOBAL FUNCTION END <----------------------- */

/* -------------------------------------------- */
static void power_enable_fp(void *api_object)
{
    (void)api_object;

    if(power_is_on == false)
    {
        power_is_on = true;
        printf("[GUC ] ACIK\r\n");
    }
}
/* -------------------------------------------- */
static void power_disable_fp(void *api_object)
{
    (void)api_object;

    if(power_is_on == true)
    {
        power_is_on = false;
        printf("[GUC ] KAPALI\r\n");
    }
}
/* ------------------------------------------------------------------------------------------------------------------------------- */
static void transmit_data_fp(void *called_by_object, void *api_object, const unsigned char *tx_data, unsigned int tx_data_length)
{
    (void)called_by_object;
    (void)api_object;

    uartSendBytes(tx_data, (uint16_t)tx_data_length);

    unsigned int print_length = tx_data_length;

    while(print_length > 0 &&
         (tx_data[print_length - 1] == '\r' || tx_data[print_length - 1] == '\n'))
    {
        print_length--;
    }

    printf(">> %.*s\r\n", (int)print_length, (const char *)tx_data);
}
/* ------------------------------------------------------------------- */
static void ble_connection_success_fp(void *called_by_object, void *api_object)
{
    (void)called_by_object;
    (void)api_object;
    BSP_LED_On(LED_GREEN);

    g_app.flag.ble = CONNECTION_SUCCESS;

    printf("[BLE ] BAGLANDI\r\n");
}
/* ------------------------------------------------------------------- */
static void ble_connection_fail_fp(void *called_by_object, void *api_object)
{
    (void)called_by_object;
    (void)api_object;
    BSP_LED_Off(LED_GREEN);
    g_app.flag.ble = CONNECTION_FAIL;

    printf("[BLE ] KOPTU\r\n");
}
/* ------------------------------------------------------------------- */
static void wifi_connection_success_fp(void *called_by_object, void *api_object)
{
    (void)called_by_object;
    (void)api_object;

    BSP_LED_On(LED_RED);

    g_app.flag.wifi = CONNECTION_SUCCESS;

    printf("[WIFI] BAGLANDI\r\n");
}
/* ------------------------------------------------------------------- */
static void wifi_connection_fail_fp(void *called_by_object, void *api_object)
{
    (void)called_by_object;
    (void)api_object;
    BSP_LED_Off(LED_RED);
    g_app.flag.wifi = CONNECTION_FAIL;

    printf("[WIFI] KOPTU\r\n");
}
/* ------------------------------------------------------------------- */
static void tcp_connection_success_fp(void *called_by_object, void *api_object)
{
    (void)called_by_object;
    (void)api_object;
    BSP_LED_On(LED_YELLOW);
    g_app.flag.tcp = CONNECTION_SUCCESS;

    printf("[TCP ] BAGLANDI\r\n");
}
/* ------------------------------------------------------------------- */
static void tcp_connection_fail_fp(void *called_by_object, void *api_object)
{
    (void)called_by_object;
    (void)api_object;
    BSP_LED_Off(LED_YELLOW);
    g_app.flag.tcp = CONNECTION_FAIL;

    BSP_LED_Off(LED_YELLOW);
    printf("[TCP ] KOPTU\r\n");
}
/* ------------------------------------------------------------------------------------------------------------------------------- */
static void received_data_fp(void *called_by_object, void *api_object, const unsigned char *rx_data, unsigned int rx_data_length, fc41d_transmit_channel channel)
{
    (void)called_by_object;
    (void)api_object;

    queueWriteData(&g_app.queue, rx_data, (uint16_t)rx_data_length);

    printf("[%s] %.*s\r\n", channel_name(channel), (int)rx_data_length, (const char *)rx_data);
}
/* -------------------------------------------- */
static const char *channel_name(fc41d_transmit_channel channel)
{
    switch(channel)
    {
        case TRANSMIT_BLE: return "BLE ";
        case TRANSMIT_TCP: return "TCP ";
        default:           return "----";
    }
}
