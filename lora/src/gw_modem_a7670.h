#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool    modem_present;
    bool    sim_ready;
    bool    net_ok;       /* Da dang ky mang 4G (CEREG=1 home hoac 5 roaming) + co IP */
    bool    mqtt_ok;      /* Da ket noi MQTT tren A7670C */
    uint8_t csq;          /* 0..31 */
    char    operator_name[24];
    char    ip[24];
} gw_modem_status_t;

typedef struct {
    void (*on_mqtt_rx)(const char *topic, const char *payload);
    void (*on_status_changed)(const gw_modem_status_t *st);
    void (*on_network_time)(int64_t epoch_sec);
    void (*on_debug)(const char *msg);
} gw_modem_callbacks_t;

/* Khoi tao UART1 (TX=IO17, RX=IO18, 115200 8N1) & chan DTR=IO41 */
esp_err_t gw_modem_init(const gw_modem_callbacks_t *cb);

/* Goi dinh ky trong net_mqtt_task (~50..100ms): doc URC + duy tri dang ky 4G (khong treo Wi-Fi) */
void gw_modem_tick(bool enable_4g);

/* Lay trang thai hien tai cua module A7670C */
void gw_modem_get_status(gw_modem_status_t *out);

/* Yeu cau reset mem A7670C (AT+CRESET) */
void gw_modem_request_reset(void);

/* Quan ly phien MQTT tich hop tren A7670C (AT+CMQTT*) */
bool gw_modem_mqtt_connect(const char *client_id, const char *host, int port,
                           uint16_t keepalive_s, const char *sub_topic);
bool gw_modem_mqtt_subscribe(const char *sub_topic);
bool gw_modem_mqtt_publish(const char *topic, const char *payload, bool retain);
void gw_modem_mqtt_disconnect(void);
bool gw_modem_mqtt_is_connected(void);

#ifdef __cplusplus
}
#endif
