#include "gw_net_mqtt.h"
#include "board_config.h"
#include "gw_modem_a7670.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netdb.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "gw_net_mqtt";

#define MQTT_PUB_QUEUE_LEN      16U
#define MQTT_RX_BUF_SIZE        1024U
#define MQTT_PING_INTERVAL_MS   25000U
#define MQTT_PING_TIMEOUT_MS    15000U
#define WIFI_RETRY_INTERVAL_MS  5000U

typedef enum {
    PUB_KIND_TELEMETRY = 0,
    PUB_KIND_CONFIG_SYNC,
    PUB_KIND_GW_STATE,
    PUB_KIND_GW_ENV,
    PUB_KIND_GW_ENV_CFG,
    PUB_KIND_ALARM_CLEAR,
    PUB_KIND_GW_ENERGY,
} pub_kind_t;

typedef struct {
    pub_kind_t      kind;
    gw_telemetry_t  tlm;
    int             rssi;
    float           snr;
    uint8_t         node_id;
    gw_limits_t     lim;
    gw_relay_cfg_t  relay_cfg;
    bool            relay_on;
    bool            relay_trip;
    gw_env_limits_t gw_env_lim;
    int16_t         gw_temp_x10;
    uint16_t        gw_hum_pct;
    bool            gw_dht_ok;
    uint8_t         gw_alarm_mask;
    gw_net_status_t net;
    char            src[12];
    bool            node_synced;
} mqtt_pub_msg_t;

static SemaphoreHandle_t s_net_mutex = NULL;
static QueueHandle_t s_pub_queue = NULL;
static gw_net_callbacks_t s_cb = {0};

static gw_net_status_t s_status = {0};
static char s_wifi_ssid[33] = {0};
static char s_wifi_pass[65] = {0};
static char s_wifi_ip[24] = "0.0.0.0";
static char s_g4_ip[24] = "0.0.0.0";
static char s_energy_json[440] = {0};
static bool s_wifi_started = false;
static bool s_wifi_connecting = false;
static bool s_wifi_reconnect_req = false;
static bool s_wifi_creds_dirty = false;
static bool s_wifi_scan_req = false;
static uint32_t s_last_wifi_attempt_ms = 0U;
static bool s_sntp_started = false;

#define GW_MIN_VALID_EPOCH 1700000000LL

static void notify_net_changed(void);

static void sntp_time_sync_cb(struct timeval *tv)
{
    (void)tv;
    time_t now_s = 0;
    struct tm ti = {0};
    time(&now_s);
    localtime_r(&now_s, &ti);
    ESP_LOGI(TAG, "SNTP RTC synced (GMT+7): %04d-%02d-%02d %02d:%02d:%02d (epoch=%lld)",
             ti.tm_year + 1900, ti.tm_mon + 1, ti.tm_mday,
             ti.tm_hour, ti.tm_min, ti.tm_sec, (long long)now_s);
    notify_net_changed();
}

static void start_sntp_once(void)
{
    static uint8_t s_sntp_srv_idx = 0U;
    static const char *const k_servers[2] = { "time.google.com", "pool.ntp.org" };
    setenv("TZ", "ICT-7", 1);
    tzset();
    if (s_sntp_started) {
        if (!gw_net_get_unix_time(NULL)) {
            s_sntp_srv_idx ^= 1U;
            esp_sntp_setservername(0, k_servers[s_sntp_srv_idx]);
            (void)esp_sntp_restart();
            ESP_LOGI(TAG, "SNTP retry (%s, GMT+7)", k_servers[s_sntp_srv_idx]);
        }
        return;
    }
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, k_servers[0]);
    esp_sntp_set_time_sync_notification_cb(sntp_time_sync_cb);
    esp_sntp_init();
    s_sntp_started = true;
    ESP_LOGI(TAG, "SNTP internal RTC started (%s, GMT+7)", k_servers[0]);
}

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void lock_net(void)
{
    if (s_net_mutex != NULL) (void)xSemaphoreTake(s_net_mutex, portMAX_DELAY);
}

static void unlock_net(void)
{
    if (s_net_mutex != NULL) (void)xSemaphoreGive(s_net_mutex);
}

static void notify_net_changed(void)
{
    if (s_cb.on_net_changed != NULL) s_cb.on_net_changed();
}

/* =========================================================================
 * 4G SIMCom A7670C Uplink Integration (UART1 TX=IO17 RX=IO18, non-blocking)
 * ========================================================================= */
static void handle_inbound_publish(const char *topic, const char *payload, bool retained);

static bool refresh_active_uplink_locked(void)
{
    gw_net_active_t next_act = GW_NET_ACT_NONE;
    const char *next_ip = "0.0.0.0";

    if (s_status.mode == GW_NET_MODE_WIFI) {
        if (s_status.wifi_ok) {
            next_act = GW_NET_ACT_WIFI;
            next_ip = s_wifi_ip;
        }
    } else if (s_status.mode == GW_NET_MODE_4G) {
        if (s_status.g4_ok) {
            next_act = GW_NET_ACT_4G;
            next_ip = s_g4_ip;
        }
    } else if (s_status.mode == GW_NET_MODE_AUTO) {
        if (s_status.wifi_ok) {
            next_act = GW_NET_ACT_WIFI;
            next_ip = s_wifi_ip;
        } else if (s_status.g4_ok) {
            next_act = GW_NET_ACT_4G;
            next_ip = s_g4_ip;
        }
    }

    const bool changed = (s_status.active != next_act) ||
                         (strcmp(s_status.ip, next_ip) != 0);
    s_status.active = next_act;
    strlcpy(s_status.ip, next_ip, sizeof(s_status.ip));
    return changed;
}

static void cb_modem_mqtt_rx(const char *topic, const char *payload)
{
    handle_inbound_publish(topic, payload, false);
}

static void cb_modem_status(const gw_modem_status_t *st)
{
    if (st == NULL) return;
    bool changed = false;
    lock_net();
    if (s_status.g4_ok != st->net_ok ||
        s_status.g4_csq != st->csq ||
        strcmp(s_status.operator_name, st->operator_name) != 0) {
        changed = true;
    }
    s_status.g4_ok = st->net_ok;
    s_status.g4_csq = st->csq;
    strlcpy(s_status.operator_name, st->operator_name, sizeof(s_status.operator_name));
    strlcpy(s_g4_ip, st->ip[0] ? st->ip : "0.0.0.0", sizeof(s_g4_ip));
    if (refresh_active_uplink_locked()) {
        changed = true;
    }
    if (s_status.active == GW_NET_ACT_4G && s_status.mqtt_ok != st->mqtt_ok) {
        s_status.mqtt_ok = st->mqtt_ok;
        changed = true;
    }
    unlock_net();
    if (changed) notify_net_changed();
}

static void cb_modem_network_time(int64_t epoch_sec)
{
    if (epoch_sec < GW_MIN_VALID_EPOCH) return;
    if (gw_net_get_unix_time(NULL)) return; /* Uu tien SNTP neu da dong bo */
    struct timeval tv = {
        .tv_sec = (time_t)epoch_sec,
        .tv_usec = 0,
    };
    (void)settimeofday(&tv, NULL);
    notify_net_changed();
}

static void cb_modem_debug(const char *msg)
{
    if (msg != NULL && msg[0] != '\0') {
        (void)gw_hmi_send_dbg(msg);
    }
}

/* =========================================================================
 * Wi-Fi STA Event Handler (non-blocking)
 * ========================================================================= */
static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT) {
        if (id == WIFI_EVENT_STA_START) {
            ESP_LOGI(TAG, "Wi-Fi STA started");
        } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
            lock_net();
            s_wifi_connecting = false;
            s_status.wifi_ok = false;
            s_status.wifi_rssi = 0;
            strlcpy(s_wifi_ip, "0.0.0.0", sizeof(s_wifi_ip));
            (void)refresh_active_uplink_locked();
            unlock_net();
            ESP_LOGW(TAG, "Wi-Fi disconnected");
            notify_net_changed();
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ev = (const ip_event_got_ip_t *)data;
        wifi_ap_record_t ap = {0};
        int16_t rssi = -60;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            rssi = ap.rssi;
        }
        lock_net();
        s_wifi_connecting = false;
        s_status.wifi_ok = true;
        s_status.wifi_rssi = rssi;
        snprintf(s_wifi_ip, sizeof(s_wifi_ip), IPSTR, IP2STR(&ev->ip_info.ip));
        (void)refresh_active_uplink_locked();
        unlock_net();
        ESP_LOGI(TAG, "Wi-Fi connected: IP=%s RSSI=%d dBm", s_wifi_ip, (int)rssi);
        start_sntp_once();
        notify_net_changed();
    }
}

static bool wifi_should_run(gw_net_mode_t mode, const char *ssid)
{
    return (mode == GW_NET_MODE_WIFI || mode == GW_NET_MODE_AUTO) &&
           ssid != NULL && ssid[0] != '\0';
}

static void wifi_apply_config_and_connect(const char *ssid, const char *pass)
{
    wifi_config_t wcfg = {0};
    strlcpy((char *)wcfg.sta.ssid, ssid, sizeof(wcfg.sta.ssid));
    strlcpy((char *)wcfg.sta.password, pass ? pass : "", sizeof(wcfg.sta.password));
    wcfg.sta.threshold.authmode = (pass != NULL && pass[0] != '\0')
                                      ? WIFI_AUTH_WPA2_PSK
                                      : WIFI_AUTH_OPEN;
    wcfg.sta.pmf_cfg.capable = true;
    wcfg.sta.pmf_cfg.required = false;

    if (!s_wifi_started) {
        if (esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK &&
            esp_wifi_set_config(WIFI_IF_STA, &wcfg) == ESP_OK &&
            esp_wifi_start() == ESP_OK) {
            s_wifi_started = true;
        }
    } else {
        (void)esp_wifi_disconnect();
        (void)esp_wifi_set_config(WIFI_IF_STA, &wcfg);
    }

    if (s_wifi_started) {
        s_wifi_connecting = true;
        s_last_wifi_attempt_ms = now_ms();
        ESP_LOGI(TAG, "Connecting Wi-Fi SSID='%s'...", ssid);
        (void)esp_wifi_connect();
    }
}

static void wifi_stop_if_running(void)
{
    if (!s_wifi_started) return;
    (void)esp_wifi_disconnect();
    (void)esp_wifi_stop();
    s_wifi_started = false;
    s_wifi_connecting = false;
    lock_net();
    s_status.wifi_ok = false;
    s_status.wifi_rssi = 0;
    strlcpy(s_wifi_ip, "0.0.0.0", sizeof(s_wifi_ip));
    (void)refresh_active_uplink_locked();
    unlock_net();
    notify_net_changed();
}

static void wifi_perform_scan_and_notify(void)
{
    bool started_for_scan = false;
    bool was_connecting = s_wifi_connecting;

    if (!s_wifi_started) {
        if (esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK && esp_wifi_start() == ESP_OK) {
            s_wifi_started = true;
            started_for_scan = true;
        }
    } else if (was_connecting) {
        (void)esp_wifi_disconnect();
        s_wifi_connecting = false;
    }

    gw_wifi_ap_t top[GW_WIFI_SCAN_MAX];
    uint8_t count = 0U;

    if (s_wifi_started) {
        wifi_scan_config_t sc = {
            .ssid = NULL,
            .bssid = NULL,
            .channel = 0,
            .show_hidden = false,
            .scan_type = WIFI_SCAN_TYPE_ACTIVE,
        };
        if (esp_wifi_scan_start(&sc, true) == ESP_OK) {
            uint16_t ap_num = 16U;
            wifi_ap_record_t recs[16];
            if (esp_wifi_scan_get_ap_records(&ap_num, recs) == ESP_OK) {
                for (uint16_t i = 0; i < ap_num; ++i) {
                    const char *name = (const char *)recs[i].ssid;
                    if (name[0] == '\0') continue;
                    bool dup = false;
                    for (uint8_t k = 0; k < count; ++k) {
                        if (strcmp(top[k].ssid, name) == 0) {
                            if (recs[i].rssi > top[k].rssi) top[k].rssi = recs[i].rssi;
                            dup = true;
                            break;
                        }
                    }
                    if (dup) continue;
                    if (count < GW_WIFI_SCAN_MAX) {
                        strlcpy(top[count].ssid, name, sizeof(top[count].ssid));
                        top[count].rssi = recs[i].rssi;
                        count++;
                    } else {
                        /* Thay the AP yeu nhat neu AP moi manh hon */
                        uint8_t worst = 0U;
                        for (uint8_t k = 1U; k < count; ++k) {
                            if (top[k].rssi < top[worst].rssi) worst = k;
                        }
                        if (recs[i].rssi > top[worst].rssi) {
                            strlcpy(top[worst].ssid, name, sizeof(top[worst].ssid));
                            top[worst].rssi = recs[i].rssi;
                        }
                    }
                }
                /* Sap xep giam dan theo RSSI */
                for (uint8_t i = 0; i < count; ++i) {
                    for (uint8_t j = (uint8_t)(i + 1U); j < count; ++j) {
                        if (top[j].rssi > top[i].rssi) {
                            gw_wifi_ap_t tmp = top[i];
                            top[i] = top[j];
                            top[j] = tmp;
                        }
                    }
                }
            }
        }
    }

    ESP_LOGI(TAG, "Wi-Fi scan done: %u APs sent to HMI", (unsigned)count);
    if (s_cb.on_wifi_scan_done != NULL) {
        s_cb.on_wifi_scan_done(top, count);
    }

    if (started_for_scan) {
        bool want = false;
        lock_net();
        want = wifi_should_run(s_status.mode, s_wifi_ssid);
        unlock_net();
        if (!want) {
            wifi_stop_if_running();
        }
    } else if (was_connecting) {
        lock_net();
        s_wifi_reconnect_req = true;
        unlock_net();
    }
}

/* =========================================================================
 * Lightweight JSON helpers for MQTT Telemetry & Config
 * ========================================================================= */
static bool json_find_number(const char *json, const char *key, double *out)
{
    char pat[32];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (p == NULL) return false;
    p += strlen(pat);
    while (*p != '\0' && (*p == ' ' || *p == '\t' || *p == ':' || *p == '\r' || *p == '\n')) p++;
    if (*p == '\0') return false;
    if (strncmp(p, "true", 4) == 0) { *out = 1.0; return true; }
    if (strncmp(p, "false", 5) == 0) { *out = 0.0; return true; }
    char *end = NULL;
    double v = strtod(p, &end);
    if (end == p) return false;
    *out = v;
    return true;
}

static bool json_is_internal_src(const char *json)
{
    const char *p = strstr(json, "\"src\"");
    if (p == NULL) return false;
    p += 5;
    while (*p != '\0' && (*p == ' ' || *p == '\t' || *p == ':')) p++;
    return strncmp(p, "\"hmi\"", 5) == 0 ||
           strncmp(p, "\"gw\"", 4) == 0 ||
           strncmp(p, "\"node\"", 6) == 0;
}

static bool parse_config_json(const char *json, gw_limits_patch_t *out)
{
    if (json == NULL || out == NULL) return false;
    if (json_is_internal_src(json)) return false; /* Chong echo loop noi bo */

    memset(out, 0, sizeof(*out));
    double v = 0.0;

    if (json_find_number(json, "period_s", &v)) {
        out->values.period_s = (uint16_t)(v < 0.0 ? 0 : llround(v));
        out->field_mask |= GW_PATCH_PERIOD;
    }
    if (json_find_number(json, "volt_max", &v)) {
        out->values.volt_max = (uint16_t)(v < 0.0 ? 0 : llround(v));
        out->field_mask |= GW_PATCH_VOLT;
    }
    if (json_find_number(json, "amp_max", &v)) {
        out->values.amp_max_x10 = (uint16_t)(v < 0.0 ? 0 : llround(v * 10.0));
        out->field_mask |= GW_PATCH_AMP;
    }
    if (json_find_number(json, "watt_max", &v)) {
        out->values.watt_max = (uint16_t)(v < 0.0 ? 0 : llround(v));
        out->field_mask |= GW_PATCH_WATT;
    }
    if (json_find_number(json, "temp_max", &v)) {
        out->values.temp_max = (uint16_t)(v < 0.0 ? 0 : llround(v));
        out->field_mask |= GW_PATCH_TEMP;
    }
    if (json_find_number(json, "hum_max", &v)) {
        out->values.hum_max = (uint16_t)(v < 0.0 ? 0 : llround(v));
        out->field_mask |= GW_PATCH_HUM;
    }

    if (json_find_number(json, "volt_en", &v)) {
        if (v != 0.0) out->values.en_mask |= GW_LIMIT_MASK_VOLT;
        out->field_mask |= GW_PATCH_VOLT_EN;
    }
    if (json_find_number(json, "amp_en", &v)) {
        if (v != 0.0) out->values.en_mask |= GW_LIMIT_MASK_AMP;
        out->field_mask |= GW_PATCH_AMP_EN;
    }
    if (json_find_number(json, "watt_en", &v)) {
        if (v != 0.0) out->values.en_mask |= GW_LIMIT_MASK_WATT;
        out->field_mask |= GW_PATCH_WATT_EN;
    }
    if (json_find_number(json, "temp_en", &v)) {
        if (v != 0.0) out->values.en_mask |= GW_LIMIT_MASK_TEMP;
        out->field_mask |= GW_PATCH_TEMP_EN;
    }
    if (json_find_number(json, "hum_en", &v)) {
        if (v != 0.0) out->values.en_mask |= GW_LIMIT_MASK_HUM;
        out->field_mask |= GW_PATCH_HUM_EN;
    }

    if (json_find_number(json, "buzzer", &v)) {
        out->values.buzzer = (v != 0.0) ? 1U : 0U;
        out->field_mask |= GW_PATCH_BUZZER;
    }
    if (json_find_number(json, "buzzer_node", &v)) {
        out->values.buzzer_node = (v != 0.0) ? 1U : 0U;
        out->field_mask |= GW_PATCH_BUZZER_NODE;
    }

    return out->field_mask != 0U;
}

static bool json_find_hhmm_min(const char *json, const char *key, uint16_t *out_min)
{
    char pat[32];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (p == NULL) return false;
    p += strlen(pat);
    while (*p != '\0' && (*p == ' ' || *p == '\t' || *p == ':' || *p == '\r' || *p == '\n')) p++;
    if (*p != '"') return false;
    p++;
    int hh = 0, mm = 0;
    if (sscanf(p, "%d:%d", &hh, &mm) == 2 && hh >= 0 && hh <= 23 && mm >= 0 && mm <= 59) {
        *out_min = (uint16_t)(hh * 60 + mm);
        return true;
    }
    return false;
}

static bool parse_relay_json(const char *json, gw_relay_patch_t *out)
{
    if (json == NULL || out == NULL) return false;
    if (json_is_internal_src(json)) return false;

    memset(out, 0, sizeof(*out));
    double v = 0.0;
    uint16_t mins = 0U;

    if (json_find_number(json, "relay_mode", &v)) {
        int m = (int)llround(v);
        if (m < 0) m = 0;
        if (m > (int)GW_RELAY_AUTO) m = (int)GW_RELAY_AUTO;
        out->cfg.mode = (uint8_t)m;
        out->has_mode = true;
    } else if (json_find_number(json, "relay_on", &v)) {
        out->cfg.mode = (v != 0.0) ? (uint8_t)GW_RELAY_ON : (uint8_t)GW_RELAY_OFF;
        out->has_mode = true;
    }
    if (json_find_number(json, "relay_auto_cut", &v)) {
        out->cfg.auto_cut = (v != 0.0) ? 1U : 0U;
        out->has_auto_cut = true;
    }
    if (json_find_number(json, "sched_on_min", &v)) {
        int m = (int)llround(v);
        if (m < 0) m = 0;
        out->cfg.on_min = (uint16_t)(m % 1440);
        out->has_on_min = true;
    } else if (json_find_hhmm_min(json, "sched_on", &mins)) {
        out->cfg.on_min = mins;
        out->has_on_min = true;
    }
    if (json_find_number(json, "sched_off_min", &v)) {
        int m = (int)llround(v);
        if (m < 0) m = 0;
        out->cfg.off_min = (uint16_t)(m % 1440);
        out->has_off_min = true;
    } else if (json_find_hhmm_min(json, "sched_off", &mins)) {
        out->cfg.off_min = mins;
        out->has_off_min = true;
    }

    return out->has_mode || out->has_auto_cut || out->has_on_min || out->has_off_min;
}

static int format_limits_json(char *buf, size_t cap, const gw_limits_t *lim,
                              const gw_relay_cfg_t *rcfg, bool actual_on, bool tripped,
                              const char *src, bool node_synced)
{
    const uint8_t rmode = rcfg ? rcfg->mode : (uint8_t)GW_RELAY_AUTO;
    const uint8_t rcut  = rcfg ? (rcfg->auto_cut ? 1U : 0U) : 1U;
    const uint16_t ron  = rcfg ? rcfg->on_min : (18U * 60U);
    const uint16_t roff = rcfg ? rcfg->off_min : (5U * 60U + 30U);
    return snprintf(
        buf, cap,
        "{\"period_s\":%u,\"volt_max\":%u,\"amp_max\":%.1f,\"watt_max\":%u,"
        "\"temp_max\":%u,\"hum_max\":%u,\"volt_en\":%u,\"amp_en\":%u,"
        "\"watt_en\":%u,\"temp_en\":%u,\"hum_en\":%u,\"buzzer\":%u,"
        "\"buzzer_node\":%u,\"relay_mode\":%u,\"relay_auto_cut\":%u,"
        "\"sched_on_min\":%u,\"sched_off_min\":%u,"
        "\"sched_on\":\"%02u:%02u\",\"sched_off\":\"%02u:%02u\","
        "\"relay_on\":%u,\"relay_trip\":%u,\"node_synced\":%u,\"src\":\"%s\"}",
        (unsigned)lim->period_s, (unsigned)lim->volt_max,
        (double)lim->amp_max_x10 / 10.0, (unsigned)lim->watt_max,
        (unsigned)lim->temp_max, (unsigned)lim->hum_max,
        (lim->en_mask & GW_LIMIT_MASK_VOLT) ? 1U : 0U,
        (lim->en_mask & GW_LIMIT_MASK_AMP)  ? 1U : 0U,
        (lim->en_mask & GW_LIMIT_MASK_WATT) ? 1U : 0U,
        (lim->en_mask & GW_LIMIT_MASK_TEMP) ? 1U : 0U,
        (lim->en_mask & GW_LIMIT_MASK_HUM)  ? 1U : 0U,
        lim->buzzer ? 1U : 0U,
        lim->buzzer_node ? 1U : 0U,
        (unsigned)rmode, (unsigned)rcut,
        (unsigned)ron, (unsigned)roff,
        (unsigned)(ron / 60U), (unsigned)(ron % 60U),
        (unsigned)(roff / 60U), (unsigned)(roff % 60U),
        actual_on ? 1U : 0U, tripped ? 1U : 0U,
        node_synced ? 1U : 0U,
        (src && src[0]) ? src : "gw");
}

/* =========================================================================
 * Minimal Self-Contained MQTT 3.1.1 Client over LwIP TCP Sockets
 * ========================================================================= */
static bool sock_send_all(int fd, const uint8_t *buf, size_t len)
{
    size_t sent = 0U;
    while (sent < len) {
        ssize_t n = send(fd, buf + sent, len - sent, 0);
        if (n <= 0) return false;
        sent += (size_t)n;
    }
    return true;
}

static size_t mqtt_encode_rem_len(uint8_t *out, size_t rem_len)
{
    size_t idx = 0U;
    do {
        uint8_t b = (uint8_t)(rem_len % 128U);
        rem_len /= 128U;
        if (rem_len > 0U) b |= 0x80U;
        out[idx++] = b;
    } while (rem_len > 0U && idx < 4U);
    return idx;
}

static bool mqtt_send_connect(int fd, const char *client_id, uint16_t keepalive_s)
{
    uint8_t pkt[128];
    const size_t cid_len = strlen(client_id);
    const size_t rem_len = 10U + 2U + cid_len;
    size_t p = 0U;
    pkt[p++] = 0x10U; /* CONNECT */
    p += mqtt_encode_rem_len(&pkt[p], rem_len);
    pkt[p++] = 0x00U; pkt[p++] = 0x04U;
    pkt[p++] = 'M'; pkt[p++] = 'Q'; pkt[p++] = 'T'; pkt[p++] = 'T';
    pkt[p++] = 0x04U; /* MQTT 3.1.1 */
    pkt[p++] = 0x02U; /* Clean Session */
    pkt[p++] = (uint8_t)(keepalive_s >> 8U);
    pkt[p++] = (uint8_t)(keepalive_s & 0xFFU);
    pkt[p++] = (uint8_t)(cid_len >> 8U);
    pkt[p++] = (uint8_t)(cid_len & 0xFFU);
    memcpy(&pkt[p], client_id, cid_len);
    p += cid_len;
    return sock_send_all(fd, pkt, p);
}

static bool mqtt_send_subscribe(int fd, uint16_t pkt_id, const char *topic)
{
    uint8_t pkt[128];
    const size_t tlen = strlen(topic);
    const size_t rem_len = 2U + 2U + tlen + 1U;
    size_t p = 0U;
    pkt[p++] = 0x82U; /* SUBSCRIBE QoS 1 */
    p += mqtt_encode_rem_len(&pkt[p], rem_len);
    pkt[p++] = (uint8_t)(pkt_id >> 8U);
    pkt[p++] = (uint8_t)(pkt_id & 0xFFU);
    pkt[p++] = (uint8_t)(tlen >> 8U);
    pkt[p++] = (uint8_t)(tlen & 0xFFU);
    memcpy(&pkt[p], topic, tlen);
    p += tlen;
    pkt[p++] = 0x01U; /* Requested QoS 1 */
    return sock_send_all(fd, pkt, p);
}

static bool mqtt_send_publish(int fd, const char *topic, const char *payload, bool retain)
{
    uint8_t pkt[640];
    const size_t tlen = strlen(topic);
    const size_t plen = strlen(payload);
    const size_t rem_len = 2U + tlen + plen;
    if (1U + 4U + rem_len > sizeof(pkt)) return false;

    size_t p = 0U;
    pkt[p++] = (uint8_t)(0x30U | (retain ? 0x01U : 0x00U)); /* PUBLISH QoS 0 */
    p += mqtt_encode_rem_len(&pkt[p], rem_len);
    pkt[p++] = (uint8_t)(tlen >> 8U);
    pkt[p++] = (uint8_t)(tlen & 0xFFU);
    memcpy(&pkt[p], topic, tlen);
    p += tlen;
    memcpy(&pkt[p], payload, plen);
    p += plen;
    return sock_send_all(fd, pkt, p);
}

static bool mqtt_send_puback(int fd, uint16_t pkt_id)
{
    const uint8_t pkt[4] = { 0x40U, 0x02U, (uint8_t)(pkt_id >> 8U), (uint8_t)(pkt_id & 0xFFU) };
    return sock_send_all(fd, pkt, sizeof(pkt));
}

static bool mqtt_send_pingreq(int fd)
{
    const uint8_t pkt[2] = { 0xC0U, 0x00U };
    return sock_send_all(fd, pkt, sizeof(pkt));
}

static int tcp_connect_broker(const char *host, int port)
{
    struct addrinfo hints = {0};
    struct addrinfo *res = NULL;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    char port_str[12];
    snprintf(port_str, sizeof(port_str), "%d", port);
    if (getaddrinfo(host, port_str, &hints, &res) != 0 || res == NULL) {
        return -1;
    }

    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) {
        freeaddrinfo(res);
        return -1;
    }

    struct timeval tv = { .tv_sec = 5, .tv_usec = 0 };
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    (void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    int flags = fcntl(fd, F_GETFL, 0);
    (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    int rc = connect(fd, res->ai_addr, res->ai_addrlen);
    freeaddrinfo(res);

    if (rc < 0 && errno != EINPROGRESS) {
        close(fd);
        return -1;
    }
    if (rc != 0) {
        fd_set wfds;
        FD_ZERO(&wfds);
        FD_SET(fd, &wfds);
        struct timeval ctv = { .tv_sec = 5, .tv_usec = 0 };
        if (select(fd + 1, NULL, &wfds, NULL, &ctv) <= 0) {
            close(fd);
            return -1;
        }
        int so_err = 0;
        socklen_t slen = sizeof(so_err);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &slen) < 0 || so_err != 0) {
            close(fd);
            return -1;
        }
    }
    (void)fcntl(fd, F_SETFL, flags);
    return fd;
}

static uint8_t parse_node_id_from_topic(const char *topic)
{
    const char *p = strstr(topic, "/node");
    if (p == NULL) return 0U;
    p += 5;
    if (*p < '1' || *p > '9') return 0U;
    const unsigned id = (unsigned)(*p - '0');
    return gw_node_id_valid((uint8_t)id) ? (uint8_t)id : 0U;
}

static void handle_inbound_publish(const char *topic, const char *payload, bool retained)
{
    /* Lenh cai nguong DHT tu Gateway tu Web: lora_pzem_s3_2026/gateway/env_config */
    if (strstr(topic, "/gateway/env_config") != NULL) {
        if (retained || json_is_internal_src(payload)) return;
        gw_env_limits_t lim;
        gw_env_limits_defaults(&lim);
        double v = 0.0;
        bool any = false;
        if (json_find_number(payload, "period_s", &v)) { lim.period_s = (uint16_t)llround(v); any = true; }
        if (json_find_number(payload, "temp_max", &v)) { lim.temp_max = (uint16_t)llround(v); any = true; }
        if (json_find_number(payload, "hum_max",  &v)) { lim.hum_max  = (uint16_t)llround(v); any = true; }
        if (json_find_number(payload, "temp_en",  &v)) {
            if (v != 0.0) lim.en_mask |= GW_LIMIT_MASK_TEMP;
            else lim.en_mask &= (uint8_t)~GW_LIMIT_MASK_TEMP;
            any = true;
        }
        if (json_find_number(payload, "hum_en",   &v)) {
            if (v != 0.0) lim.en_mask |= GW_LIMIT_MASK_HUM;
            else lim.en_mask &= (uint8_t)~GW_LIMIT_MASK_HUM;
            any = true;
        }
        if (any && s_cb.on_mqtt_gw_env_cfg != NULL) {
            gw_env_limits_clamp(&lim);
            ESP_LOGI(TAG, "MQTT gateway env_config RX: per=%us T=%u H=%u mask=0x%02X",
                     (unsigned)lim.period_s, (unsigned)lim.temp_max,
                     (unsigned)lim.hum_max, (unsigned)lim.en_mask);
            s_cb.on_mqtt_gw_env_cfg(&lim);
        }
        return;
    }

    if (strstr(topic, "/config") == NULL || strstr(topic, "/config_state") != NULL) {
        return;
    }

    /* Lenh dieu khien Gateway tu Web: lora_pzem_s3_2026/gateway/config */
    if (strstr(topic, "/gateway/config") != NULL) {
        if (retained || json_is_internal_src(payload)) return;
        double v = 0.0;
        bool has_mode = false;
        gw_net_mode_t mode = GW_NET_MODE_AUTO;
        bool has_mute = false;
        bool mute_all = false;
        if (json_find_number(payload, "mode", &v)) {
            int mi = (int)llround(v);
            if (mi >= (int)GW_NET_MODE_OFF && mi <= (int)GW_NET_MODE_AUTO) {
                has_mode = true;
                mode = (gw_net_mode_t)mi;
            }
        }
        if (json_find_number(payload, "mute_all", &v)) {
            has_mute = true;
            mute_all = (v != 0.0);
        }
        if ((has_mode || has_mute) && s_cb.on_mqtt_gw_cmd != NULL) {
            ESP_LOGI(TAG, "MQTT gateway cmd RX: has_mode=%u(%u) has_mute=%u(%u)",
                     has_mode ? 1U : 0U, (unsigned)mode,
                     has_mute ? 1U : 0U, mute_all ? 1U : 0U);
            s_cb.on_mqtt_gw_cmd(has_mode, mode, has_mute, mute_all);
        }
        if (json_find_number(payload, "clear_alarm", &v) && s_cb.on_mqtt_alarm_clear != NULL) {
            int ci = (int)llround(v);
            if (ci >= 0 && ci <= (int)GW_NODE_COUNT) {
                ESP_LOGI(TAG, "MQTT alarm clear RX: src=%d", ci);
                s_cb.on_mqtt_alarm_clear((uint8_t)ci);
            }
        }
        return;
    }

    const uint8_t node_id = parse_node_id_from_topic(topic);
    if (!gw_node_id_valid(node_id)) return;

    if (retained) {
        /* Bo qua lenh retained cu tren broker khi moi ket noi lai MQTT:
         * NVS tren Gateway la nguon su that duy nhat va se tu push config_state len Node-RED. */
        ESP_LOGI(TAG, "Ignored stale retained MQTT config on node=%u", (unsigned)node_id);
        return;
    }

    gw_limits_patch_t patch;
    const bool has_lim = parse_config_json(payload, &patch);
    gw_relay_patch_t rpatch;
    const bool has_rly = parse_relay_json(payload, &rpatch);

    if (has_lim) {
        ESP_LOGI(TAG, "MQTT config RX node=%u mask=0x%04X", (unsigned)node_id,
                 (unsigned)patch.field_mask);
        if (s_cb.on_mqtt_config != NULL) {
            s_cb.on_mqtt_config(node_id, &patch);
        }
    }
    if (has_rly) {
        ESP_LOGI(TAG, "MQTT relay RX node=%u mode=%u cut=%u on=%u off=%u",
                 (unsigned)node_id, (unsigned)rpatch.cfg.mode,
                 (unsigned)rpatch.cfg.auto_cut, (unsigned)rpatch.cfg.on_min,
                 (unsigned)rpatch.cfg.off_min);
        if (s_cb.on_mqtt_relay != NULL) {
            s_cb.on_mqtt_relay(node_id, &rpatch);
        }
    }
}

static void mqtt_set_connected(bool connected)
{
    bool changed = false;
    lock_net();
    if (s_status.mqtt_ok != connected) {
        s_status.mqtt_ok = connected;
        changed = true;
    }
    unlock_net();
    if (changed) notify_net_changed();
}

static bool format_pub_item(const mqtt_pub_msg_t *m, char *topic, size_t topic_cap,
                            char *payload, size_t pay_cap, bool *out_retain)
{
    if (m->kind == PUB_KIND_TELEMETRY) {
        const gw_telemetry_t *t = &m->tlm;
        const uint8_t hmi_st = gw_map_hmi_sensor_status(t->status);
        int64_t epoch = 0;
        char ts_part[64] = "";
        if (gw_net_get_unix_time(&epoch)) {
            time_t now_s = (time_t)epoch;
            struct tm ti = {0};
            localtime_r(&now_s, &ti);
            snprintf(ts_part, sizeof(ts_part),
                     ",\"ts\":%lld,\"time\":\"%04d-%02d-%02d %02d:%02d:%02d\"",
                     (long long)epoch,
                     ti.tm_year + 1900, ti.tm_mon + 1, ti.tm_mday,
                     ti.tm_hour, ti.tm_min, ti.tm_sec);
        }
        snprintf(topic, topic_cap, "%s/node%u/telemetry",
                 GW_MQTT_TOPIC_PREFIX, (unsigned)t->node_id);
        snprintf(payload, pay_cap,
                 "{\"node_id\":%u,\"seq\":%u,\"volt\":%.1f,\"amp\":%.2f,"
                 "\"watt\":%.1f,\"kwh\":%.2f,\"temp\":%d,\"hum\":%u,"
                 "\"rssi\":%d,\"snr\":%.1f,\"status\":%u,\"pzem_ok\":%u,\"dht_ok\":%u,"
                 "\"relay\":%u,\"relay_trip\":%u,\"relay_mode\":%u%s}",
                 (unsigned)t->node_id, (unsigned)t->seq,
                 (double)t->voltage_v,
                 (double)t->current_ma / 1000.0,
                 (double)t->power_mw / 1000.0,
                 (double)t->energy_wh / 1000.0,
                 (int)t->temperature_c,
                 (unsigned)t->humidity_percent,
                 m->rssi, (double)m->snr,
                 (unsigned)hmi_st,
                 (hmi_st & GW_HMI_ST_PZEM_ERR) ? 0U : 1U,
                 (hmi_st & GW_HMI_ST_DHT_ERR) ? 0U : 1U,
                 m->relay_on ? 1U : 0U,
                 m->relay_trip ? 1U : 0U,
                 (unsigned)m->relay_cfg.mode,
                 ts_part);
        *out_retain = false;
        return true;
    } else if (m->kind == PUB_KIND_CONFIG_SYNC) {
        /* Chi publish trang thai chuan hoa len config_state (retained=true),
         * KHONG ghi nguoc len topic lenh /config de tranh vong lap va lenh cu. */
        snprintf(topic, topic_cap, "%s/node%u/config_state",
                 GW_MQTT_TOPIC_PREFIX, (unsigned)m->node_id);
        format_limits_json(payload, pay_cap, &m->lim, &m->relay_cfg,
                           m->relay_on, m->relay_trip, m->src, m->node_synced);
        *out_retain = true;
        return true;
    } else if (m->kind == PUB_KIND_GW_STATE) {
        char ssid_s[33], ip_s[24], op_s[24];
        size_t j = 0U;
        for (size_t i = 0; m->net.ssid[i] != '\0' && j + 1U < sizeof(ssid_s); ++i) {
            char c = m->net.ssid[i];
            if (c != '"' && c != '\\' && (unsigned char)c >= 0x20U) ssid_s[j++] = c;
        }
        ssid_s[j] = '\0';
        if (ssid_s[0] == '\0') strlcpy(ssid_s, "--", sizeof(ssid_s));
        strlcpy(ip_s, m->net.ip[0] ? m->net.ip : "0.0.0.0", sizeof(ip_s));
        j = 0U;
        for (size_t i = 0; m->net.operator_name[i] != '\0' && j + 1U < sizeof(op_s); ++i) {
            char c = m->net.operator_name[i];
            if (c != '"' && c != '\\' && (unsigned char)c >= 0x20U) op_s[j++] = c;
        }
        op_s[j] = '\0';
        if (op_s[0] == '\0') strlcpy(op_s, "--", sizeof(op_s));

        snprintf(topic, topic_cap, "%s/gateway/state", GW_MQTT_TOPIC_PREFIX);
        snprintf(payload, pay_cap,
                 "{\"mode\":%u,\"active\":%u,\"wifi_ok\":%u,\"wifi_rssi\":%d,"
                 "\"g4_ok\":%u,\"g4_csq\":%u,\"mqtt_en\":%u,\"gw_buzzer\":%u,"
                 "\"ssid\":\"%.32s\",\"ip\":\"%.23s\",\"op\":\"%.23s\",\"src\":\"%.10s\"}",
                 (unsigned)m->net.mode, (unsigned)m->net.active,
                 m->net.wifi_ok ? 1U : 0U, (int)m->net.wifi_rssi,
                 m->net.g4_ok ? 1U : 0U, (unsigned)m->net.g4_csq,
                 m->net.mqtt_en ? 1U : 0U, m->net.gw_buzzer_en ? 1U : 0U,
                 ssid_s, ip_s, op_s, m->src[0] ? m->src : "gw");
        *out_retain = true;
        return true;
    } else if (m->kind == PUB_KIND_GW_ENV) {
        snprintf(topic, topic_cap, "%s/gateway/env", GW_MQTT_TOPIC_PREFIX);
        if (m->gw_dht_ok) {
            snprintf(payload, pay_cap,
                     "{\"temp\":%.1f,\"hum\":%u,\"dht_ok\":1,\"over_temp\":%u,\"over_hum\":%u,\"alarm\":%u}",
                     (double)m->gw_temp_x10 / 10.0,
                     (unsigned)m->gw_hum_pct,
                     (m->gw_alarm_mask & GW_LIMIT_MASK_TEMP) ? 1U : 0U,
                     (m->gw_alarm_mask & GW_LIMIT_MASK_HUM) ? 1U : 0U,
                     m->gw_alarm_mask ? 1U : 0U);
        } else {
            snprintf(payload, pay_cap, "{\"temp\":null,\"hum\":null,\"dht_ok\":0,\"alarm\":0}");
        }
        *out_retain = false;
        return true;
    } else if (m->kind == PUB_KIND_GW_ENV_CFG) {
        snprintf(topic, topic_cap, "%s/gateway/env_config", GW_MQTT_TOPIC_PREFIX);
        snprintf(payload, pay_cap,
                 "{\"period_s\":%u,\"temp_max\":%u,\"hum_max\":%u,\"temp_en\":%u,\"hum_en\":%u,\"src\":\"%.10s\"}",
                 (unsigned)m->gw_env_lim.period_s,
                 (unsigned)m->gw_env_lim.temp_max,
                 (unsigned)m->gw_env_lim.hum_max,
                 (m->gw_env_lim.en_mask & GW_LIMIT_MASK_TEMP) ? 1U : 0U,
                 (m->gw_env_lim.en_mask & GW_LIMIT_MASK_HUM) ? 1U : 0U,
                 m->src[0] ? m->src : "gw");
        *out_retain = true;
        return true;
    } else if (m->kind == PUB_KIND_ALARM_CLEAR) {
        snprintf(topic, topic_cap, "%s/gateway/alarm_event", GW_MQTT_TOPIC_PREFIX);
        snprintf(payload, pay_cap,
                 "{\"action\":\"clear\",\"src\":%u,\"origin\":\"%.10s\"}",
                 (unsigned)m->node_id,
                 m->src[0] ? m->src : "hmi");
        *out_retain = false;
        return true;
    } else if (m->kind == PUB_KIND_GW_ENERGY) {
        snprintf(topic, topic_cap, "%s/gateway/energy", GW_MQTT_TOPIC_PREFIX);
        lock_net();
        strlcpy(payload, s_energy_json, pay_cap);
        unlock_net();
        if (payload[0] == '\0') return false;
        *out_retain = true;
        return true;
    }
    return false;
}

static void process_pub_item(int fd, const mqtt_pub_msg_t *m)
{
    char topic[96];
    char payload[448];
    bool retain = false;
    if (format_pub_item(m, topic, sizeof(topic), payload, sizeof(payload), &retain)) {
        (void)mqtt_send_publish(fd, topic, payload, retain);
    }
}

static void process_pub_item_4g(const mqtt_pub_msg_t *m)
{
    char topic[96];
    char payload[448];
    bool retain = false;
    if (format_pub_item(m, topic, sizeof(topic), payload, sizeof(payload), &retain)) {
        (void)gw_modem_mqtt_publish(topic, payload, retain);
    }
}

static void net_mqtt_task(void *arg)
{
    (void)arg;
    uint8_t mac[6] = {0};
    (void)esp_efuse_mac_get_default(mac);
    char client_id[32];
    char client_id_4g[36];
    snprintf(client_id, sizeof(client_id), "lora_gw_s3_%02X%02X%02X",
             mac[3], mac[4], mac[5]);
    snprintf(client_id_4g, sizeof(client_id_4g), "lora_gw_4g_%02X%02X%02X",
             mac[3], mac[4], mac[5]);

    char sub_topic[64];
    char sub_env_topic[64];
    snprintf(sub_topic, sizeof(sub_topic), "%s/+/config", GW_MQTT_TOPIC_PREFIX);
    snprintf(sub_env_topic, sizeof(sub_env_topic), "%s/gateway/env_config", GW_MQTT_TOPIC_PREFIX);

    int sock = -1;
    uint8_t rx_buf[MQTT_RX_BUF_SIZE];
    size_t rx_len = 0U;
    uint16_t next_pkt_id = 1U;
    uint32_t backoff_ms = 2000U;
    uint32_t next_mqtt_attempt_ms = 0U;
    uint32_t backoff_4g_ms = 2000U;
    uint32_t next_4g_mqtt_ms = 0U;
    uint32_t last_ping_ms = 0U;
    uint32_t last_rx_ms = 0U;
    uint32_t last_rssi_poll_ms = 0U;
    bool ping_outstanding = false;
    (void)esp_task_wdt_add(NULL);

    for (;;) {
        (void)esp_task_wdt_reset();
        const uint32_t t = now_ms();
        gw_net_mode_t mode;
        gw_net_active_t active;
        bool mqtt_en;
        bool wifi_ok;
        bool creds_dirty;
        bool reconnect_req;
        bool scan_req;
        char ssid[33];
        char pass[65];

        lock_net();
        mode = s_status.mode;
        mqtt_en = s_status.mqtt_en;
        wifi_ok = s_status.wifi_ok;
        creds_dirty = s_wifi_creds_dirty;
        reconnect_req = s_wifi_reconnect_req;
        scan_req = s_wifi_scan_req;
        s_wifi_creds_dirty = false;
        s_wifi_reconnect_req = false;
        s_wifi_scan_req = false;
        strlcpy(ssid, s_wifi_ssid, sizeof(ssid));
        strlcpy(pass, s_wifi_pass, sizeof(pass));
        unlock_net();

        if (scan_req) {
            wifi_perform_scan_and_notify();
            (void)esp_task_wdt_reset();
        }

        /* 1) Quan ly ket noi Wi-Fi */
        if (!wifi_should_run(mode, ssid)) {
            if (sock >= 0) {
                close(sock);
                sock = -1;
                mqtt_set_connected(false);
            }
            wifi_stop_if_running();
        } else {
            if (creds_dirty || reconnect_req) {
                if (sock >= 0) {
                    close(sock);
                    sock = -1;
                    mqtt_set_connected(false);
                }
                wifi_apply_config_and_connect(ssid, pass);
            } else if (!wifi_ok && !s_wifi_connecting &&
                       (uint32_t)(t - s_last_wifi_attempt_ms) >= WIFI_RETRY_INTERVAL_MS) {
                wifi_apply_config_and_connect(ssid, pass);
            } else if (wifi_ok && (uint32_t)(t - last_rssi_poll_ms) >= 5000U) {
                last_rssi_poll_ms = t;
                wifi_ap_record_t ap = {0};
                if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
                    lock_net();
                    s_status.wifi_rssi = ap.rssi;
                    unlock_net();
                }
                /* Neu da co Wi-Fi ma chua dong bo duoc gio -> thu lai SNTP moi 15s */
                static uint32_t s_last_sntp_retry_ms = 0U;
                if (!gw_net_get_unix_time(NULL) &&
                    (uint32_t)(t - s_last_sntp_retry_ms) >= 15000U) {
                    s_last_sntp_retry_ms = t;
                    start_sntp_once();
                }
            }
        }

        /* 1.5) Quan ly module 4G SIMCom A7670C (khong block Wi-Fi) */
        const bool enable_4g = (mode == GW_NET_MODE_4G || mode == GW_NET_MODE_AUTO);
        gw_modem_tick(enable_4g);
        (void)esp_task_wdt_reset();

        /* Cap nhat kenh Uplink dang hoat dong (AUTO uu tien Wi-Fi, mat Wi-Fi tu chuyen 4G) */
        bool act_changed = false;
        lock_net();
        act_changed = refresh_active_uplink_locked();
        active = s_status.active;
        unlock_net();
        if (act_changed) notify_net_changed();

        /* 2) Dong kenh MQTT khong con active */
        const bool use_wifi_mqtt = mqtt_en && (mode != GW_NET_MODE_OFF) && (active == GW_NET_ACT_WIFI);
        const bool use_4g_mqtt   = mqtt_en && (mode != GW_NET_MODE_OFF) && (active == GW_NET_ACT_4G);

        if (!use_wifi_mqtt && sock >= 0) {
            close(sock);
            sock = -1;
            if (!use_4g_mqtt) mqtt_set_connected(false);
        }
        if (!use_4g_mqtt && gw_modem_mqtt_is_connected()) {
            gw_modem_mqtt_disconnect();
            if (!use_wifi_mqtt) mqtt_set_connected(false);
        }

        /* 2A) Nhanh MQTT qua 4G A7670C (AT+CMQTT*) */
        if (use_4g_mqtt) {
            if (!gw_modem_mqtt_is_connected()) {
                if ((int32_t)(t - next_4g_mqtt_ms) >= 0) {
                    if (gw_modem_mqtt_connect(client_id_4g, GW_MQTT_BROKER_HOST,
                                              GW_MQTT_BROKER_PORT, GW_MQTT_KEEPALIVE_S,
                                              sub_topic)) {
                        (void)gw_modem_mqtt_subscribe(sub_env_topic);
                        backoff_4g_ms = 2000U;
                        mqtt_set_connected(true);
                    } else {
                        mqtt_set_connected(false);
                        next_4g_mqtt_ms = now_ms() + backoff_4g_ms;
                        if (backoff_4g_ms < 30000U) backoff_4g_ms *= 2U;
                    }
                }
            } else {
                mqtt_pub_msg_t pub;
                while (gw_modem_mqtt_is_connected() &&
                       xQueueReceive(s_pub_queue, &pub, 0) == pdTRUE) {
                    process_pub_item_4g(&pub);
                }
            }
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        /* 2B) Nhanh MQTT qua Wi-Fi LwIP TCP */
        if (!use_wifi_mqtt) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        if (sock < 0) {
            if ((int32_t)(t - next_mqtt_attempt_ms) < 0) {
                vTaskDelay(pdMS_TO_TICKS(100));
                continue;
            }
            ESP_LOGI(TAG, "Connecting MQTT %s:%d as %s...",
                     GW_MQTT_BROKER_HOST, GW_MQTT_BROKER_PORT, client_id);
            sock = tcp_connect_broker(GW_MQTT_BROKER_HOST, GW_MQTT_BROKER_PORT);
            (void)esp_task_wdt_reset();
            bool ok = false;
            if (sock >= 0 && mqtt_send_connect(sock, client_id, GW_MQTT_KEEPALIVE_S)) {
                uint8_t connack[4] = {0};
                ssize_t r = recv(sock, connack, sizeof(connack), 0);
                if (r == 4 && connack[0] == 0x20U && connack[1] == 0x02U && connack[3] == 0x00U) {
                    ok = mqtt_send_subscribe(sock, next_pkt_id++, sub_topic) &&
                         mqtt_send_subscribe(sock, next_pkt_id++, sub_env_topic);
                }
            }
            if (!ok) {
                if (sock >= 0) {
                    close(sock);
                    sock = -1;
                }
                mqtt_set_connected(false);
                ESP_LOGW(TAG, "MQTT connect failed; retry in %lu ms", (unsigned long)backoff_ms);
                next_mqtt_attempt_ms = now_ms() + backoff_ms;
                if (backoff_ms < 30000U) backoff_ms *= 2U;
                vTaskDelay(pdMS_TO_TICKS(100));
                continue;
            }

            rx_len = 0U;
            backoff_ms = 2000U;
            last_ping_ms = now_ms();
            last_rx_ms = last_ping_ms;
            ping_outstanding = false;
            mqtt_set_connected(true);
            ESP_LOGI(TAG, "MQTT connected to %s:%d", GW_MQTT_BROKER_HOST, GW_MQTT_BROKER_PORT);
        }

        /* 3) Gui het hang doi Telemetry / Config_state */
        mqtt_pub_msg_t pub;
        while (sock >= 0 && xQueueReceive(s_pub_queue, &pub, 0) == pdTRUE) {
            process_pub_item(sock, &pub);
        }

        /* 4) Keepalive PINGREQ / timeout */
        const uint32_t t2 = now_ms();
        if (!ping_outstanding && (uint32_t)(t2 - last_ping_ms) >= MQTT_PING_INTERVAL_MS) {
            if (!mqtt_send_pingreq(sock)) {
                close(sock);
                sock = -1;
                mqtt_set_connected(false);
                continue;
            }
            last_ping_ms = t2;
            ping_outstanding = true;
        } else if (ping_outstanding && (uint32_t)(t2 - last_ping_ms) >= MQTT_PING_TIMEOUT_MS) {
            ESP_LOGW(TAG, "MQTT ping timeout; reconnecting");
            close(sock);
            sock = -1;
            mqtt_set_connected(false);
            continue;
        }

        /* 5) Doc khung MQTT tu EMQX (non-blocking 100ms) */
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(sock, &rfds);
        struct timeval tv = { .tv_sec = 0, .tv_usec = 100000 };
        int sel = select(sock + 1, &rfds, NULL, NULL, &tv);
        if (sel < 0) {
            close(sock);
            sock = -1;
            mqtt_set_connected(false);
            continue;
        }
        if (sel == 0) continue;

        if (rx_len >= sizeof(rx_buf)) rx_len = 0U;
        ssize_t n = recv(sock, rx_buf + rx_len, sizeof(rx_buf) - rx_len, 0);
        if (n <= 0) {
            ESP_LOGW(TAG, "MQTT TCP closed (rc=%d)", (int)n);
            close(sock);
            sock = -1;
            mqtt_set_connected(false);
            continue;
        }
        rx_len += (size_t)n;
        last_rx_ms = now_ms();
        (void)last_rx_ms;

        /* Giai ma tat ca goi MQTT hoan chinh trong rx_buf */
        size_t offset = 0U;
        while (offset + 2U <= rx_len) {
            const uint8_t hdr = rx_buf[offset];
            size_t mult = 1U;
            size_t rem_len = 0U;
            size_t rl_bytes = 0U;
            bool rl_complete = false;
            for (size_t i = 0; i < 4U && (offset + 1U + i) < rx_len; ++i) {
                uint8_t b = rx_buf[offset + 1U + i];
                rem_len += (size_t)(b & 0x7FU) * mult;
                mult *= 128U;
                rl_bytes++;
                if ((b & 0x80U) == 0U) {
                    rl_complete = true;
                    break;
                }
            }
            if (!rl_complete) break;
            const size_t total = 1U + rl_bytes + rem_len;
            if (total > sizeof(rx_buf)) {
                rx_len = 0U;
                offset = 0U;
                break;
            }
            if (offset + total > rx_len) break;

            const uint8_t ptype = (uint8_t)(hdr & 0xF0U);
            const uint8_t *body = &rx_buf[offset + 1U + rl_bytes];

            if (ptype == 0xD0U) { /* PINGRESP */
                ping_outstanding = false;
            } else if (ptype == 0x30U && rem_len >= 2U) { /* PUBLISH */
                const uint8_t qos = (uint8_t)((hdr >> 1U) & 0x03U);
                const bool retained = (hdr & 0x01U) != 0U;
                const size_t tlen = ((size_t)body[0] << 8U) | body[1];
                size_t pos = 2U + tlen;
                uint16_t pid = 0U;
                if (qos > 0U && pos + 2U <= rem_len) {
                    pid = (uint16_t)(((uint16_t)body[pos] << 8U) | body[pos + 1U]);
                    pos += 2U;
                }
                if (pos <= rem_len) {
                    char topic_str[96];
                    char pay_str[384];
                    const size_t tc = (tlen < sizeof(topic_str) - 1U) ? tlen : (sizeof(topic_str) - 1U);
                    memcpy(topic_str, body + 2U, tc);
                    topic_str[tc] = '\0';

                    const size_t plen = rem_len - pos;
                    const size_t pc = (plen < sizeof(pay_str) - 1U) ? plen : (sizeof(pay_str) - 1U);
                    memcpy(pay_str, body + pos, pc);
                    pay_str[pc] = '\0';

                    if (qos == 1U) {
                        (void)mqtt_send_puback(sock, pid);
                    }
                    handle_inbound_publish(topic_str, pay_str, retained);
                }
            }
            offset += total;
        }
        if (offset > 0U) {
            if (offset < rx_len) {
                memmove(rx_buf, rx_buf + offset, rx_len - offset);
                rx_len -= offset;
            } else {
                rx_len = 0U;
            }
        }
    }
}

esp_err_t gw_net_start(const gw_nvs_config_t *initial_cfg, const gw_net_callbacks_t *cb)
{
    if (cb != NULL) s_cb = *cb;

    s_net_mutex = xSemaphoreCreateMutex();
    s_pub_queue = xQueueCreate(MQTT_PUB_QUEUE_LEN, sizeof(mqtt_pub_msg_t));
    ESP_RETURN_ON_FALSE(s_net_mutex != NULL && s_pub_queue != NULL,
                        ESP_ERR_NO_MEM, TAG, "Net alloc failed");

    lock_net();
    memset(&s_status, 0, sizeof(s_status));
    s_status.mode = initial_cfg ? initial_cfg->net_mode : GW_NET_MODE_AUTO;
    s_status.active = GW_NET_ACT_NONE;
    s_status.mqtt_en = initial_cfg ? initial_cfg->mqtt_en : true;
    s_status.gw_buzzer_en = initial_cfg ? initial_cfg->gw_buzzer_en : true;
    strlcpy(s_wifi_ssid, initial_cfg ? initial_cfg->wifi_ssid : "", sizeof(s_wifi_ssid));
    strlcpy(s_wifi_pass, initial_cfg ? initial_cfg->wifi_pass : "", sizeof(s_wifi_pass));
    strlcpy(s_status.ssid, s_wifi_ssid[0] ? s_wifi_ssid : "--", sizeof(s_status.ssid));
    strlcpy(s_status.ip, "0.0.0.0", sizeof(s_status.ip));
    strlcpy(s_status.operator_name, "Wait4G", sizeof(s_status.operator_name));
    s_wifi_creds_dirty = (s_wifi_ssid[0] != '\0');
    unlock_net();

    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif init failed");
    esp_err_t ev_err = esp_event_loop_create_default();
    if (ev_err != ESP_OK && ev_err != ESP_ERR_INVALID_STATE) return ev_err;
    (void)esp_netif_create_default_wifi_sta();

    wifi_init_config_t winit = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&winit), TAG, "wifi init failed");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "wifi storage failed");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                   &wifi_event_handler, NULL),
                        TAG, "wifi event reg failed");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                   &wifi_event_handler, NULL),
                        TAG, "ip event reg failed");

    setenv("TZ", "ICT-7", 1);
    tzset();

    const gw_modem_callbacks_t mcb = {
        .on_mqtt_rx = cb_modem_mqtt_rx,
        .on_status_changed = cb_modem_status,
        .on_network_time = cb_modem_network_time,
        .on_debug = cb_modem_debug,
    };
    const esp_err_t merr = gw_modem_init(&mcb);
    if (merr != ESP_OK) {
        ESP_LOGW(TAG, "A7670C init failed (%s); Wi-Fi still available", esp_err_to_name(merr));
    }

    const BaseType_t ok = xTaskCreatePinnedToCore(
        net_mqtt_task, "gw_net_mqtt", 8192U, NULL, 3U, NULL, 1);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "net task failed");

    ESP_LOGI(TAG, "Net/MQTT task ready on Core 1 (broker=%s:%d)",
             GW_MQTT_BROKER_HOST, GW_MQTT_BROKER_PORT);
    return ESP_OK;
}

void gw_net_apply_settings(gw_net_mode_t mode, bool mqtt_en, bool gw_buzzer_en)
{
    lock_net();
    const bool mode_changed = (s_status.mode != mode);
    s_status.mode = mode;
    s_status.mqtt_en = mqtt_en;
    s_status.gw_buzzer_en = gw_buzzer_en;
    if (mode_changed && wifi_should_run(mode, s_wifi_ssid)) {
        s_wifi_reconnect_req = true;
    }
    (void)refresh_active_uplink_locked();
    unlock_net();
    notify_net_changed();
}

void gw_net_set_wifi_credentials(const char *ssid, const char *pass)
{
    if (ssid == NULL || ssid[0] == '\0') return;
    lock_net();
    strlcpy(s_wifi_ssid, ssid, sizeof(s_wifi_ssid));
    strlcpy(s_wifi_pass, pass ? pass : "", sizeof(s_wifi_pass));
    strlcpy(s_status.ssid, s_wifi_ssid, sizeof(s_status.ssid));
    if (s_status.mode == GW_NET_MODE_OFF || s_status.mode == GW_NET_MODE_4G) {
        s_status.mode = GW_NET_MODE_WIFI;
    }
    s_wifi_creds_dirty = true;
    unlock_net();
    notify_net_changed();
}

void gw_net_request_wifi_reconnect(void)
{
    lock_net();
    s_wifi_reconnect_req = true;
    unlock_net();
}

void gw_net_request_wifi_scan(void)
{
    lock_net();
    s_wifi_scan_req = true;
    unlock_net();
}

void gw_net_request_4g_reset(void)
{
    gw_modem_request_reset();
}

void gw_net_get_status(gw_net_status_t *out)
{
    if (out == NULL) return;
    lock_net();
    *out = s_status;
    unlock_net();
}

bool gw_net_get_unix_time(int64_t *out_epoch)
{
    const time_t now_s = time(NULL);
    if ((int64_t)now_s < GW_MIN_VALID_EPOCH) {
        return false;
    }
    if (out_epoch != NULL) {
        *out_epoch = (int64_t)now_s;
    }
    return true;
}

void gw_net_publish_telemetry(const gw_telemetry_t *tlm, int rssi, float snr,
                              const gw_relay_cfg_t *rcfg, bool actual_on, bool tripped)
{
    if (tlm == NULL || s_pub_queue == NULL) return;
    bool connected = false;
    lock_net();
    connected = s_status.mqtt_ok;
    unlock_net();
    if (!connected) return; /* Khong don goi telemetry cu khi dang mat mang MQTT */
    mqtt_pub_msg_t m;
    memset(&m, 0, sizeof(m));
    m.kind = PUB_KIND_TELEMETRY;
    m.tlm = *tlm;
    m.rssi = rssi;
    m.snr = snr;
    if (rcfg != NULL) {
        m.relay_cfg = *rcfg;
    } else {
        gw_relay_defaults(tlm->node_id, &m.relay_cfg);
    }
    m.relay_on = actual_on;
    m.relay_trip = tripped;
    (void)xQueueSend(s_pub_queue, &m, 0);
}

void gw_net_publish_config_state(uint8_t node_id, const gw_limits_t *lim,
                                 const gw_relay_cfg_t *rcfg, bool actual_on, bool tripped,
                                 const char *src, bool node_synced)
{
    if (!gw_node_id_valid(node_id) || lim == NULL || s_pub_queue == NULL) return;
    mqtt_pub_msg_t m;
    memset(&m, 0, sizeof(m));
    m.kind = PUB_KIND_CONFIG_SYNC;
    m.node_id = node_id;
    m.lim = *lim;
    if (rcfg != NULL) {
        m.relay_cfg = *rcfg;
    } else {
        gw_relay_defaults(node_id, &m.relay_cfg);
    }
    m.relay_on = actual_on;
    m.relay_trip = tripped;
    m.node_synced = node_synced;
    strlcpy(m.src, (src && src[0]) ? src : "gw", sizeof(m.src));
    (void)xQueueSend(s_pub_queue, &m, 0);
}

void gw_net_publish_gw_state(const char *src)
{
    if (s_pub_queue == NULL) return;
    mqtt_pub_msg_t m;
    memset(&m, 0, sizeof(m));
    m.kind = PUB_KIND_GW_STATE;
    lock_net();
    m.net = s_status;
    unlock_net();
    strlcpy(m.src, (src && src[0]) ? src : "gw", sizeof(m.src));
    (void)xQueueSend(s_pub_queue, &m, 0);
}

void gw_net_publish_gw_env(int16_t temp_x10, uint16_t hum_pct, bool dht_ok, uint8_t alarm_mask)
{
    if (s_pub_queue == NULL) return;
    bool connected = false;
    lock_net();
    connected = s_status.mqtt_ok;
    unlock_net();
    if (!connected) return;
    mqtt_pub_msg_t m;
    memset(&m, 0, sizeof(m));
    m.kind = PUB_KIND_GW_ENV;
    m.gw_temp_x10 = temp_x10;
    m.gw_hum_pct = hum_pct;
    m.gw_dht_ok = dht_ok;
    m.gw_alarm_mask = alarm_mask;
    (void)xQueueSend(s_pub_queue, &m, 0);
}

void gw_net_publish_gw_env_config(const gw_env_limits_t *lim, const char *src)
{
    if (lim == NULL || s_pub_queue == NULL) return;
    mqtt_pub_msg_t m;
    memset(&m, 0, sizeof(m));
    m.kind = PUB_KIND_GW_ENV_CFG;
    m.gw_env_lim = *lim;
    strlcpy(m.src, (src && src[0]) ? src : "gw", sizeof(m.src));
    (void)xQueueSend(s_pub_queue, &m, 0);
}

void gw_net_publish_alarm_clear(uint8_t src, const char *origin)
{
    if (s_pub_queue == NULL) return;
    mqtt_pub_msg_t m;
    memset(&m, 0, sizeof(m));
    m.kind = PUB_KIND_ALARM_CLEAR;
    m.node_id = src;
    strlcpy(m.src, (origin && origin[0]) ? origin : "hmi", sizeof(m.src));
    (void)xQueueSend(s_pub_queue, &m, 0);
}

void gw_net_publish_gw_energy(const char *json_payload)
{
    if (json_payload == NULL || json_payload[0] == '\0' || s_pub_queue == NULL) return;
    lock_net();
    strlcpy(s_energy_json, json_payload, sizeof(s_energy_json));
    unlock_net();
    mqtt_pub_msg_t m;
    memset(&m, 0, sizeof(m));
    m.kind = PUB_KIND_GW_ENERGY;
    (void)xQueueSend(s_pub_queue, &m, 0);
}
