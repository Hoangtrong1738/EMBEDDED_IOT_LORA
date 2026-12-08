#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "gateway_protocol.h"
#include "gw_hmi_uart.h"
#include "gw_limits.h"
#include "gw_nvs.h"

#define GW_WIFI_SCAN_MAX 5U

typedef struct {
    char    ssid[33];
    int16_t rssi;
} gw_wifi_ap_t;

typedef struct {
    void (*on_mqtt_config)(uint8_t node_id, const gw_limits_patch_t *patch);
    void (*on_mqtt_relay)(uint8_t node_id, const gw_relay_patch_t *patch);
    void (*on_mqtt_gw_cmd)(bool has_mode, gw_net_mode_t mode,
                           bool has_mute, bool mute_all);
    void (*on_mqtt_gw_env_cfg)(const gw_env_limits_t *lim);
    void (*on_mqtt_alarm_clear)(uint8_t src);
    void (*on_net_changed)(void);
    void (*on_wifi_scan_done)(const gw_wifi_ap_t *aps, uint8_t count);
} gw_net_callbacks_t;

esp_err_t gw_net_start(const gw_nvs_config_t *initial_cfg, const gw_net_callbacks_t *cb);
void gw_net_apply_settings(gw_net_mode_t mode, bool mqtt_en, bool gw_buzzer_en);
void gw_net_set_wifi_credentials(const char *ssid, const char *pass);
void gw_net_request_wifi_reconnect(void);
void gw_net_request_wifi_scan(void);
void gw_net_request_4g_reset(void);
void gw_net_get_status(gw_net_status_t *out);
bool gw_net_get_unix_time(int64_t *out_epoch);

void gw_net_publish_telemetry(const gw_telemetry_t *tlm, int rssi, float snr,
                              const gw_relay_cfg_t *rcfg, bool actual_on, bool tripped);
void gw_net_publish_config_state(uint8_t node_id, const gw_limits_t *lim,
                                 const gw_relay_cfg_t *rcfg, bool actual_on, bool tripped,
                                 const char *src, bool node_synced);
void gw_net_publish_gw_state(const char *src);
void gw_net_publish_gw_env(int16_t temp_x10, uint16_t hum_pct, bool dht_ok, uint8_t alarm_mask);
void gw_net_publish_gw_env_config(const gw_env_limits_t *lim, const char *src);
void gw_net_publish_alarm_clear(uint8_t src, const char *origin);
void gw_net_publish_gw_energy(const char *json_payload);
