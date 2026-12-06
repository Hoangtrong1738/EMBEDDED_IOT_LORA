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
    uint16_t period_s;      /* 2..60 s, mac dinh 5 s */
    uint16_t temp_max;      /* 20..100 C, mac dinh 55 C */
    uint16_t hum_max;       /* 30..100 %, mac dinh 85 % */
    uint8_t  en_mask;       /* GW_LIMIT_MASK_TEMP | GW_LIMIT_MASK_HUM */
} gw_env_limits_t;

typedef struct {
    gw_limits_t     limits[GW_NODE_COUNT];
    gw_relay_cfg_t  relay[GW_NODE_COUNT];
    gw_env_limits_t gw_env_lim;
    gw_net_mode_t   net_mode;
    bool            mqtt_en;
    bool            gw_buzzer_en;
    char            wifi_ssid[33];
    char            wifi_pass[65];
} gw_nvs_config_t;

void gw_env_limits_defaults(gw_env_limits_t *lim);
void gw_env_limits_clamp(gw_env_limits_t *lim);

esp_err_t gw_nvs_init(void);
void gw_nvs_defaults(gw_nvs_config_t *cfg);
esp_err_t gw_nvs_load(gw_nvs_config_t *cfg);
esp_err_t gw_nvs_save_limits(uint8_t node_id, const gw_limits_t *lim);
esp_err_t gw_nvs_save_relay(uint8_t node_id, const gw_relay_cfg_t *relay_cfg);
esp_err_t gw_nvs_save_gw_env_limits(const gw_env_limits_t *lim);
esp_err_t gw_nvs_save_net(gw_net_mode_t mode, bool mqtt_en, bool gw_buzzer_en);
esp_err_t gw_nvs_save_wifi(const char *ssid, const char *pass);
