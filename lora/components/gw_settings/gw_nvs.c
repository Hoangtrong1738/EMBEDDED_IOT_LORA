#include "gw_nvs.h"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "gw_nvs";
#define GW_NVS_NS "gw_cfg"

esp_err_t gw_nvs_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS partition truncated/new version, erasing");
        err = nvs_flash_erase();
        if (err != ESP_OK) return err;
        err = nvs_flash_init();
    }
    return err;
}

void gw_nvs_defaults(gw_nvs_config_t *cfg)
{
    if (cfg == NULL) return;
    memset(cfg, 0, sizeof(*cfg));
    for (uint8_t i = 0; i < GW_NODE_COUNT; ++i) {
        gw_limits_defaults(&cfg->limits[i]);
    }
    cfg->net_mode = GW_NET_MODE_AUTO;
    cfg->mqtt_en = true;
    cfg->gw_buzzer_en = true;
    strlcpy(cfg->wifi_ssid, GW_FALLBACK_WIFI_SSID, sizeof(cfg->wifi_ssid));
    strlcpy(cfg->wifi_pass, GW_FALLBACK_WIFI_PASS, sizeof(cfg->wifi_pass));
}

esp_err_t gw_nvs_load(gw_nvs_config_t *cfg)
{
    if (cfg == NULL) return ESP_ERR_INVALID_ARG;
    gw_nvs_defaults(cfg);

    nvs_handle_t h;
    esp_err_t err = nvs_open(GW_NVS_NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(TAG, "No saved NVS config yet; using defaults");
        return ESP_OK;
    }
    if (err != ESP_OK) return err;

    uint8_t u8 = 0;
    if (nvs_get_u8(h, "net_mode", &u8) == ESP_OK && u8 <= GW_NET_MODE_AUTO) {
        cfg->net_mode = (gw_net_mode_t)u8;
    }
    if (nvs_get_u8(h, "mqtt_en", &u8) == ESP_OK) {
        cfg->mqtt_en = (u8 != 0U);
    }
    if (nvs_get_u8(h, "gw_bz", &u8) == ESP_OK) {
        cfg->gw_buzzer_en = (u8 != 0U);
    }

    size_t len = sizeof(cfg->wifi_ssid);
    if (nvs_get_str(h, "wifi_ssid", cfg->wifi_ssid, &len) != ESP_OK) {
        strlcpy(cfg->wifi_ssid, GW_FALLBACK_WIFI_SSID, sizeof(cfg->wifi_ssid));
    }
    len = sizeof(cfg->wifi_pass);
    if (nvs_get_str(h, "wifi_pass", cfg->wifi_pass, &len) != ESP_OK) {
        strlcpy(cfg->wifi_pass, GW_FALLBACK_WIFI_PASS, sizeof(cfg->wifi_pass));
    }

    for (uint8_t i = 0; i < GW_NODE_COUNT; ++i) {
        char key[16];
        snprintf(key, sizeof(key), "lim_%u", (unsigned)(i + 1U));
        gw_limits_t saved;
        size_t sz = sizeof(saved);
        if (nvs_get_blob(h, key, &saved, &sz) == ESP_OK && sz == sizeof(saved)) {
            gw_limits_clamp(&saved);
            cfg->limits[i] = saved;
        }
        cfg->limits[i].buzzer = cfg->gw_buzzer_en ? 1U : 0U;
    }

    nvs_close(h);
    ESP_LOGI(TAG, "Loaded NVS: mode=%u mqtt=%u bz=%u ssid='%s'",
             (unsigned)cfg->net_mode, (unsigned)cfg->mqtt_en,
             (unsigned)cfg->gw_buzzer_en, cfg->wifi_ssid);
    return ESP_OK;
}

esp_err_t gw_nvs_save_limits(uint8_t node_id, const gw_limits_t *lim)
{
    if (node_id < 1U || node_id > GW_NODE_COUNT || lim == NULL) return ESP_ERR_INVALID_ARG;
    gw_limits_t clean = *lim;
    gw_limits_clamp(&clean);

    nvs_handle_t h;
    esp_err_t err = nvs_open(GW_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    char key[16];
    snprintf(key, sizeof(key), "lim_%u", (unsigned)node_id);
    err = nvs_set_blob(h, key, &clean, sizeof(clean));
    if (err == ESP_OK) {
        err = nvs_set_u8(h, "gw_bz", clean.buzzer ? 1U : 0U);
    }
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

esp_err_t gw_nvs_save_net(gw_net_mode_t mode, bool mqtt_en, bool gw_buzzer_en)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(GW_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    err = nvs_set_u8(h, "net_mode", (uint8_t)mode);
    if (err == ESP_OK) err = nvs_set_u8(h, "mqtt_en", mqtt_en ? 1U : 0U);
    if (err == ESP_OK) err = nvs_set_u8(h, "gw_bz", gw_buzzer_en ? 1U : 0U);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t gw_nvs_save_wifi(const char *ssid, const char *pass)
{
    if (ssid == NULL) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;
    esp_err_t err = nvs_open(GW_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    err = nvs_set_str(h, "wifi_ssid", ssid);
    if (err == ESP_OK) err = nvs_set_str(h, "wifi_pass", pass ? pass : "");
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}
