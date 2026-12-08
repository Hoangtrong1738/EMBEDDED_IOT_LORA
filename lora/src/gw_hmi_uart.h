#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "gateway_protocol.h"
#include "gw_limits.h"
#include "gw_nvs.h"

typedef enum {
    GW_NET_ACT_NONE = 0,
    GW_NET_ACT_WIFI = 1,
    GW_NET_ACT_4G   = 2,
} gw_net_active_t;

typedef enum {
    GW_HMI_NET_ACTION_APPLY          = 0,
    GW_HMI_NET_ACTION_RECONNECT_WIFI = 1,
    GW_HMI_NET_ACTION_RESET_4G       = 2,
    GW_HMI_NET_ACTION_MUTE_BUZZER    = 3,
} gw_hmi_net_action_t;

typedef struct {
    gw_net_mode_t   mode;
    gw_net_active_t active;
    bool            wifi_ok;
    int16_t         wifi_rssi;
    bool            g4_ok;
    uint8_t         g4_csq;
    bool            mqtt_en;
    bool            mqtt_ok;
    bool            gw_buzzer_en;
    char            ssid[33];
    char            ip[24];
    char            operator_name[24];
} gw_net_status_t;

typedef struct {
    void (*on_sync)(void);
    void (*on_set_limits)(uint8_t node_id, const gw_limits_t *limits);
    void (*on_set_relay)(uint8_t node_id, const gw_relay_cfg_t *relay_cfg);
    void (*on_set_gw_env)(const gw_env_limits_t *limits);
    void (*on_set_net)(gw_net_mode_t mode, bool mqtt_en, bool gw_bz, gw_hmi_net_action_t action);
    void (*on_set_wifi)(const char *ssid, const char *pass);
    void (*on_wifi_scan)(void);
    void (*on_alarm_clear)(uint8_t src);
} gw_hmi_callbacks_t;

esp_err_t gw_hmi_uart_start(const gw_hmi_callbacks_t *callbacks);
esp_err_t gw_hmi_send_tlm(const gw_telemetry_t *tlm, int rssi, float snr);
esp_err_t gw_hmi_send_lim(uint8_t node_id, const gw_limits_t *lim);
esp_err_t gw_hmi_send_relay(uint8_t node_id, const gw_relay_cfg_t *cfg,
                            bool actual_on, bool tripped);
esp_err_t gw_hmi_send_gw_env(int16_t temp_x10, uint16_t hum_pct, uint8_t status);
esp_err_t gw_hmi_send_gw_lim(const gw_env_limits_t *lim);
esp_err_t gw_hmi_send_net(const gw_net_status_t *net);
esp_err_t gw_hmi_send_ap(uint8_t idx, uint8_t total, int16_t rssi, const char *ssid);
esp_err_t gw_hmi_send_time(int64_t epoch_sec);
esp_err_t gw_hmi_send_kwh(uint8_t idx, uint32_t ymd, const uint32_t wh[GW_NODE_COUNT]);
esp_err_t gw_hmi_send_off(uint8_t node_id);
esp_err_t gw_hmi_send_alarm_clear(uint8_t src);
esp_err_t gw_hmi_send_dbg(const char *msg);
esp_err_t gw_hmi_send_ack(const char *cmd, uint8_t id, uint8_t err);
