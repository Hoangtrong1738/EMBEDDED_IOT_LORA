#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "board_config.h"
#include "gw_limits.h"

typedef enum {
    GW_NET_MODE_OFF  = 0,
    GW_NET_MODE_WIFI = 1,
    GW_NET_MODE_4G   = 2,
    GW_NET_MODE_AUTO = 3,
} gw_net_mode_t;

typedef struct {
    gw_limits_t   limits[GW_NODE_COUNT];
    gw_net_mode_t net_mode;
    bool          mqtt_en;
    bool          gw_buzzer_en;
    char          wifi_ssid[33];
    char          wifi_pass[65];
} gw_nvs_config_t;

esp_err_t gw_nvs_init(void);
void gw_nvs_defaults(gw_nvs_config_t *cfg);
esp_err_t gw_nvs_load(gw_nvs_config_t *cfg);
esp_err_t gw_nvs_save_limits(uint8_t node_id, const gw_limits_t *lim);
esp_err_t gw_nvs_save_net(gw_net_mode_t mode, bool mqtt_en, bool gw_buzzer_en);
esp_err_t gw_nvs_save_wifi(const char *ssid, const char *pass);
