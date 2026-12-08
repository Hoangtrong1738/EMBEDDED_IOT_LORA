#include "hmi_model.h"

#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "hmi_model";
#define HMI_MIN_VALID_EPOCH 1700000000LL
#define HMI_GW_NVS_NS       "gw_cfg"
#define HMI_GW_NVS_KEY      "gw_lim_v1"
#define HMI_KWH_NVS_NS      "hmi_kwh"
#define HMI_KWH_NVS_KEY     "day7_v1"

static SemaphoreHandle_t s_mutex = NULL;
static hmi_model_t s_model;
static hmi_model_t s_real_backup;
static bool s_has_backup = false;
static uint32_t s_last_demo_ms = 0U;
static uint32_t s_demo_step = 0U;
static bool s_gw_was_lost = false;
static hmi_wifi_scan_t s_wifi_scan = {0};
static hmi_alarm_log_entry_t s_alarm_log[HMI_ALARM_LOG_MAX];
static uint8_t s_alarm_log_head = 0U;   /* vi tri ghi tiep theo */
static uint8_t s_alarm_log_count = 0U;  /* so phan tu hien co (0..HMI_ALARM_LOG_MAX) */
static hmi_energy_day_t s_energy_days[HMI_ENERGY_DAYS];
static uint32_t s_energy_last_wh[HMI_NODE_COUNT];
static bool s_energy_has_last[HMI_NODE_COUNT];
static uint32_t s_energy_unsaved_wh = 0U;
static bool s_energy_from_gw = false;

static void alarm_log_push_locked(uint8_t severity, uint8_t source_id, const char *text)
{
    if (text == NULL || text[0] == '\0') return;
    hmi_alarm_log_entry_t *e = &s_alarm_log[s_alarm_log_head];
    const time_t now_s = time(NULL);
    e->epoch_s = ((int64_t)now_s >= HMI_MIN_VALID_EPOCH) ? (int64_t)now_s : 0LL;
    e->uptime_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    e->severity = severity;
    e->source_id = source_id;
    strlcpy(e->text, text, sizeof(e->text));

    s_alarm_log_head = (uint8_t)((s_alarm_log_head + 1U) % HMI_ALARM_LOG_MAX);
    if (s_alarm_log_count < HMI_ALARM_LOG_MAX) {
        s_alarm_log_count++;
    }
    s_model.alarm_log_count = s_alarm_log_count;
    s_model.alarm_log_seq++;
}

static void lock_model(void)
{
    if (s_mutex != NULL) {
        (void)xSemaphoreTake(s_mutex, portMAX_DELAY);
    }
}

static void unlock_model(void)
{
    if (s_mutex != NULL) {
        (void)xSemaphoreGive(s_mutex);
    }
}

static uint16_t clamp_u16(uint16_t v, uint16_t lo, uint16_t hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void hmi_limits_defaults(hmi_node_limits_t *lim)
{
    if (lim == NULL) return;
    lim->period_s = 10U;
    lim->volt_max = 250U;
    lim->amp_max_x10 = 100U;
    lim->watt_max = 2000U;
    lim->temp_max = 60U;
    lim->hum_max = 90U;
    lim->en_mask = HMI_MASK_ALL;
    lim->buzzer_node = 1U;
    lim->buzzer_gw = 1U;
}

static uint32_t node_offline_timeout_ms(uint16_t period_s)
{
    /* HMI chi nhan goi TLM (khong nhan heartbeat), dung 2.5x chu ky (>=20s) de tranh bao OFF gia khi retry 1 goi.
     * Khi mat ket noi thuc, Gateway van chu dong gui goi OFF,<id> ngay lap tuc. */
    const uint32_t dyn = (uint32_t)period_s * 2500U;
    return (dyn > 20000U) ? dyn : 20000U;
}

void hmi_relay_defaults(uint8_t node_id, hmi_relay_t *r)
{
    if (r == NULL) return;
    r->mode      = HMI_RELAY_AUTO;
    r->actual_on = false;
    r->tripped   = false;
    r->auto_cut  = true;
    r->on_min    = 18U * 60U;
    r->off_min   = ((node_id & 1U) == 0U) ? (23U * 60U) : (5U * 60U + 30U);
}

void hmi_relay_clamp(hmi_relay_t *r)
{
    if (r == NULL) return;
    if (r->mode > HMI_RELAY_AUTO) r->mode = HMI_RELAY_AUTO;
    if (r->on_min >= 1440U)  r->on_min  = (uint16_t)(r->on_min % 1440U);
    if (r->off_min >= 1440U) r->off_min = (uint16_t)(r->off_min % 1440U);
}

void hmi_limits_clamp(hmi_node_limits_t *lim)
{
    if (lim == NULL) return;
    lim->period_s = clamp_u16(lim->period_s, 1U, 3600U);
    lim->volt_max = clamp_u16(lim->volt_max, 200U, 300U);
    lim->amp_max_x10 = clamp_u16(lim->amp_max_x10, 5U, 300U);
    lim->watt_max = clamp_u16(lim->watt_max, 100U, 6000U);
    lim->temp_max = clamp_u16(lim->temp_max, 20U, 100U);
    lim->hum_max = clamp_u16(lim->hum_max, 30U, 100U);
    lim->en_mask &= HMI_MASK_ALL;
    lim->buzzer_node = lim->buzzer_node ? 1U : 0U;
    lim->buzzer_gw = lim->buzzer_gw ? 1U : 0U;
}

void hmi_gw_limits_defaults(hmi_gw_limits_t *lim)
{
    if (lim == NULL) return;
    lim->period_s = 5U;
    lim->temp_max = 55U;
    lim->hum_max = 85U;
    lim->en_mask = (HMI_MASK_TEMP | HMI_MASK_HUM);
}

void hmi_gw_limits_clamp(hmi_gw_limits_t *lim)
{
    if (lim == NULL) return;
    lim->period_s = clamp_u16(lim->period_s, 2U, 60U);
    lim->temp_max = clamp_u16(lim->temp_max, 20U, 100U);
    lim->hum_max = clamp_u16(lim->hum_max, 30U, 100U);
    lim->en_mask &= (uint8_t)(HMI_MASK_TEMP | HMI_MASK_HUM);
}

static void eval_gw_env_locked(hmi_gw_env_t *g)
{
    static bool s_prev_gw_dht_err = false;
    const uint8_t prev_alarm = g->alarm_mask;
    g->warn_mask = 0U;
    g->alarm_mask = 0U;
    if (!g->has_dht) {
        return;
    }
    const bool dht_err = ((g->status & HMI_ST_DHT_ERR) != 0U);
    if (dht_err) {
        if (g == &s_model.gw_env && !s_prev_gw_dht_err) {
            s_prev_gw_dht_err = true;
            alarm_log_push_locked(HMI_LOG_SEV_OFFLINE, 0U, "GW: Lỗi cảm biến DHT11");
        }
        return;
    }
    if ((g->limits.en_mask & HMI_MASK_TEMP) != 0U && g->temp_x10 > 0) {
        const uint32_t lim_t = (uint32_t)g->limits.temp_max * 10U;
        if ((uint32_t)g->temp_x10 >= lim_t) g->alarm_mask |= HMI_MASK_TEMP;
        else if ((uint32_t)g->temp_x10 * 100U >= lim_t * 85U) g->warn_mask |= HMI_MASK_TEMP;
    }
    if ((g->limits.en_mask & HMI_MASK_HUM) != 0U) {
        const uint32_t lim_h = (uint32_t)g->limits.hum_max;
        if ((uint32_t)g->hum_pct >= lim_h) g->alarm_mask |= HMI_MASK_HUM;
        else if ((uint32_t)g->hum_pct * 100U >= lim_h * 85U) g->warn_mask |= HMI_MASK_HUM;
    }
    if (g == &s_model.gw_env) {
        const uint8_t added = (uint8_t)(g->alarm_mask & ~prev_alarm);
        char msg[44];
        if (added & HMI_MASK_TEMP) {
            snprintf(msg, sizeof(msg), "GW: Quá nhiệt %.1f\xC2\xB0""C (>%u)", g->temp_x10 / 10.0f, (unsigned)g->limits.temp_max);
            alarm_log_push_locked(HMI_LOG_SEV_ALARM, 0U, msg);
        }
        if (added & HMI_MASK_HUM) {
            snprintf(msg, sizeof(msg), "GW: Quá ẩm %u%% (>%u%%)", (unsigned)g->hum_pct, (unsigned)g->limits.hum_max);
            alarm_log_push_locked(HMI_LOG_SEV_ALARM, 0U, msg);
        }
        if (g->alarm_mask == 0U && (prev_alarm != 0U || s_prev_gw_dht_err)) {
            alarm_log_push_locked(HMI_LOG_SEV_INFO, 0U, "GW: Phục hồi an toàn");
        }
        s_prev_gw_dht_err = false;
    }
}

static uint8_t clamp_brightness_pct(uint8_t pct)
{
    if (pct < 10U) return 10U;
    if (pct > 100U) return 100U;
    return pct;
}

static uint8_t brightness_load_nvs(void)
{
    uint8_t pct = 100U;
    nvs_handle_t h;
    if (nvs_open("hmi_ui", NVS_READONLY, &h) != ESP_OK) {
        return pct;
    }
    uint8_t saved = 100U;
    if (nvs_get_u8(h, "bl_pct", &saved) == ESP_OK) {
        pct = clamp_brightness_pct(saved);
    }
    nvs_close(h);
    return pct;
}

static void brightness_save_nvs(uint8_t pct)
{
    nvs_handle_t h;
    if (nvs_open("hmi_ui", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    if (nvs_set_u8(h, "bl_pct", clamp_brightness_pct(pct)) == ESP_OK) {
        (void)nvs_commit(h);
    }
    nvs_close(h);
}

static void gw_limits_load_nvs(hmi_gw_limits_t *lim)
{
    hmi_gw_limits_defaults(lim);
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        (void)nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        return;
    }
    nvs_handle_t h;
    if (nvs_open(HMI_GW_NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    hmi_gw_limits_t saved;
    size_t len = sizeof(saved);
    if (nvs_get_blob(h, HMI_GW_NVS_KEY, &saved, &len) == ESP_OK && len == sizeof(saved)) {
        hmi_gw_limits_clamp(&saved);
        *lim = saved;
    }
    nvs_close(h);
}

static void gw_limits_save_nvs(const hmi_gw_limits_t *lim)
{
    nvs_handle_t h;
    if (nvs_open(HMI_GW_NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    if (nvs_set_blob(h, HMI_GW_NVS_KEY, lim, sizeof(*lim)) == ESP_OK) {
        (void)nvs_commit(h);
    }
    nvs_close(h);
}

static uint32_t tm_to_ymd(const struct tm *ti)
{
    return (uint32_t)((ti->tm_year + 1900) * 10000 + (ti->tm_mon + 1) * 100 + ti->tm_mday);
}

static uint32_t current_ymd_or_zero(void)
{
    const time_t now_s = time(NULL);
    if ((int64_t)now_s < HMI_MIN_VALID_EPOCH) return 0U;
    struct tm ti = {0};
    localtime_r(&now_s, &ti);
    return tm_to_ymd(&ti);
}

static void energy_load_nvs(void)
{
    memset(s_energy_days, 0, sizeof(s_energy_days));
    memset(s_energy_last_wh, 0, sizeof(s_energy_last_wh));
    memset(s_energy_has_last, 0, sizeof(s_energy_has_last));
    s_energy_unsaved_wh = 0U;

    nvs_handle_t h;
    if (nvs_open(HMI_KWH_NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    hmi_energy_day_t saved[HMI_ENERGY_DAYS];
    size_t len = sizeof(saved);
    if (nvs_get_blob(h, HMI_KWH_NVS_KEY, saved, &len) == ESP_OK && len == sizeof(saved)) {
        memcpy(s_energy_days, saved, sizeof(s_energy_days));
    }
    nvs_close(h);
}

static void energy_save_nvs(const hmi_energy_day_t snap[HMI_ENERGY_DAYS])
{
    nvs_handle_t h;
    if (nvs_open(HMI_KWH_NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    if (nvs_set_blob(h, HMI_KWH_NVS_KEY, snap, sizeof(hmi_energy_day_t) * HMI_ENERGY_DAYS) == ESP_OK) {
        (void)nvs_commit(h);
    }
    nvs_close(h);
}

/* Chuan hoa cua so 7 ngay theo ngay RTC hien tai (tra ve true neu vua sang ngay moi) */
static bool energy_sync_today_locked(uint32_t today_ymd)
{
    if (today_ymd == 0U) return false;
    const uint32_t last_ymd = s_energy_days[HMI_ENERGY_DAYS - 1U].yyyymmdd;
    if (last_ymd == today_ymd) {
        return false;
    }
    if (last_ymd == 0U) {
        s_energy_days[HMI_ENERGY_DAYS - 1U].yyyymmdd = today_ymd;
        return true;
    }
    if (today_ymd > last_ymd) {
        /* Dich cua so 7 ngay ve truoc 1 o cho ngay moi */
        memmove(&s_energy_days[0], &s_energy_days[1],
                sizeof(hmi_energy_day_t) * (HMI_ENERGY_DAYS - 1U));
        memset(&s_energy_days[HMI_ENERGY_DAYS - 1U], 0, sizeof(hmi_energy_day_t));
        s_energy_days[HMI_ENERGY_DAYS - 1U].yyyymmdd = today_ymd;
        return true;
    }
    return false;
}

static void log_node_transition_locked(const hmi_node_t *n, hmi_node_state_t prev_st, uint8_t prev_alarm)
{
    if (n < &s_model.nodes[0] || n >= &s_model.nodes[HMI_NODE_COUNT]) {
        return;
    }
    char msg[44];
    const uint8_t nid = n->id;

    if (n->state == HMI_NODE_ALARM) {
        const uint8_t added = (uint8_t)(n->alarm_mask & ~prev_alarm);
        if (added & HMI_MASK_VOLT) {
            snprintf(msg, sizeof(msg), "N%02u: Quá áp %.1fV (>%uV)", (unsigned)nid, n->voltage_x10 / 10.0f, (unsigned)n->limits.volt_max);
            alarm_log_push_locked(HMI_LOG_SEV_ALARM, nid, msg);
        }
        if (added & HMI_MASK_AMP) {
            snprintf(msg, sizeof(msg), "N%02u: Quá dòng %.2fA", (unsigned)nid, n->current_ma / 1000.0f);
            alarm_log_push_locked(HMI_LOG_SEV_ALARM, nid, msg);
        }
        if (added & HMI_MASK_WATT) {
            snprintf(msg, sizeof(msg), "N%02u: Quá tải %.0fW", (unsigned)nid, n->power_mw / 1000.0f);
            alarm_log_push_locked(HMI_LOG_SEV_ALARM, nid, msg);
        }
        if (added & HMI_MASK_TEMP) {
            snprintf(msg, sizeof(msg), "N%02u: Quá nhiệt %.1f\xC2\xB0""C", (unsigned)nid, n->temp_x10 / 10.0f);
            alarm_log_push_locked(HMI_LOG_SEV_ALARM, nid, msg);
        }
        if (added & HMI_MASK_HUM) {
            snprintf(msg, sizeof(msg), "N%02u: Quá ẩm %u%%", (unsigned)nid, (unsigned)n->hum_pct);
            alarm_log_push_locked(HMI_LOG_SEV_ALARM, nid, msg);
        }
    } else if (n->state == HMI_NODE_SENSOR_ERR && prev_st != HMI_NODE_SENSOR_ERR) {
        const char *cb = ((n->status & HMI_ST_PZEM_ERR) && (n->status & HMI_ST_DHT_ERR)) ? "PZEM+DHT" :
                         (n->status & HMI_ST_PZEM_ERR) ? "PZEM-004T" : "DHT11";
        snprintf(msg, sizeof(msg), "N%02u: Lỗi cảm biến %s", (unsigned)nid, cb);
        alarm_log_push_locked(HMI_LOG_SEV_OFFLINE, nid, msg);
    } else if (n->state == HMI_NODE_OFFLINE &&
               (prev_st == HMI_NODE_ONLINE || prev_st == HMI_NODE_WARNING ||
                prev_st == HMI_NODE_ALARM || prev_st == HMI_NODE_SENSOR_ERR)) {
        snprintf(msg, sizeof(msg), "N%02u: Mất kết nối LoRa", (unsigned)nid);
        alarm_log_push_locked(HMI_LOG_SEV_OFFLINE, nid, msg);
    } else if (n->state == HMI_NODE_ONLINE &&
               (prev_st == HMI_NODE_ALARM || prev_st == HMI_NODE_OFFLINE || prev_st == HMI_NODE_SENSOR_ERR)) {
        snprintf(msg, sizeof(msg), "N%02u: Phục hồi an toàn (ON)", (unsigned)nid);
        alarm_log_push_locked(HMI_LOG_SEV_INFO, nid, msg);
    }
}

static void eval_node_locked(hmi_node_t *n, uint32_t now_ms)
{
    const hmi_node_state_t prev_st = n->state;
    const uint8_t prev_alarm = n->alarm_mask;

    n->warn_mask = 0U;
    n->alarm_mask = 0U;

    if (!n->provisioned) {
        n->state = HMI_NODE_STANDBY;
        return;
    }
    if (!s_model.demo_mode &&
        ((!s_model.net.gw_seen && now_ms >= HMI_GW_TIMEOUT_MS) ||
         (s_model.net.gw_seen && (int32_t)(now_ms - s_model.net.last_gw_rx_ms) >= (int32_t)HMI_GW_TIMEOUT_MS))) {
        n->state = HMI_NODE_OFFLINE;
        log_node_transition_locked(n, prev_st, prev_alarm);
        return;
    }
    if (n->gw_reported_offline) {
        n->state = HMI_NODE_OFFLINE;
        log_node_transition_locked(n, prev_st, prev_alarm);
        return;
    }
    if (!n->has_data) {
        /* Neu Node da khai bao (vd Node 01) nhung qua timeout van chua thay goi LoRa -> MAT SONG */
        if (now_ms >= node_offline_timeout_ms(n->limits.period_s)) {
            n->state = HMI_NODE_OFFLINE;
        } else {
            n->state = HMI_NODE_WAIT;
        }
        log_node_transition_locked(n, prev_st, prev_alarm);
        return;
    }
    if ((int32_t)(now_ms - n->last_rx_ms) >= (int32_t)node_offline_timeout_ms(n->limits.period_s)) {
        n->state = HMI_NODE_OFFLINE;
        log_node_transition_locked(n, prev_st, prev_alarm);
        return;
    }
    if ((n->status & (HMI_ST_PZEM_ERR | HMI_ST_DHT_ERR)) != 0U) {
        n->state = HMI_NODE_SENSOR_ERR;
        log_node_transition_locked(n, prev_st, prev_alarm);
        return;
    }

    const hmi_node_limits_t *l = &n->limits;

    /* Dien ap: voltage_x10 vs volt_max * 10 */
    if (l->en_mask & HMI_MASK_VOLT) {
        const uint32_t lim_v = (uint32_t)l->volt_max * 10U;
        if (n->voltage_x10 >= lim_v) {
            n->alarm_mask |= HMI_MASK_VOLT;
        } else if ((uint32_t)n->voltage_x10 * 100U >= lim_v * 85U) {
            n->warn_mask |= HMI_MASK_VOLT;
        }
    }
    /* Dong dien: current_ma vs amp_max_x10 * 100 mA */
    if (l->en_mask & HMI_MASK_AMP) {
        const uint32_t lim_ma = (uint32_t)l->amp_max_x10 * 100U;
        if (n->current_ma >= lim_ma) {
            n->alarm_mask |= HMI_MASK_AMP;
        } else if ((uint64_t)n->current_ma * 100ULL >= (uint64_t)lim_ma * 85ULL) {
            n->warn_mask |= HMI_MASK_AMP;
        }
    }
    /* Cong suat: power_mw vs watt_max * 1000 mW */
    if (l->en_mask & HMI_MASK_WATT) {
        const uint32_t lim_mw = (uint32_t)l->watt_max * 1000U;
        if (n->power_mw >= lim_mw) {
            n->alarm_mask |= HMI_MASK_WATT;
        } else if ((uint64_t)n->power_mw * 100ULL >= (uint64_t)lim_mw * 85ULL) {
            n->warn_mask |= HMI_MASK_WATT;
        }
    }
    /* Nhiet do: temp_x10 vs temp_max * 10 */
    if (l->en_mask & HMI_MASK_TEMP) {
        const int32_t lim_t = (int32_t)l->temp_max * 10;
        if (n->temp_x10 >= lim_t) {
            n->alarm_mask |= HMI_MASK_TEMP;
        } else if (n->temp_x10 > 0 && n->temp_x10 * 100 >= lim_t * 85) {
            n->warn_mask |= HMI_MASK_TEMP;
        }
    }
    /* Do am: hum_pct vs hum_max */
    if (l->en_mask & HMI_MASK_HUM) {
        const uint32_t lim_h = (uint32_t)l->hum_max;
        if (n->hum_pct >= lim_h) {
            n->alarm_mask |= HMI_MASK_HUM;
        } else if ((uint32_t)n->hum_pct * 100U >= lim_h * 85U) {
            n->warn_mask |= HMI_MASK_HUM;
        }
    }

    if (n->alarm_mask != 0U) {
        n->state = HMI_NODE_ALARM;
    } else if (n->warn_mask != 0U) {
        n->state = HMI_NODE_WARNING;
    } else {
        n->state = HMI_NODE_ONLINE;
    }
    log_node_transition_locked(n, prev_st, prev_alarm);
}

static void eval_net_and_buzzer_locked(uint32_t now_ms)
{
    hmi_net_info_t *net = &s_model.net;
    const hmi_net_state_t prev_net = net->state;

    bool any_alarm = false;
    bool any_node_bz_sounding = false;
    for (uint8_t i = 0; i < HMI_NODE_COUNT; ++i) {
        if (s_model.nodes[i].state == HMI_NODE_ALARM) {
            any_alarm = true;
            if (s_model.nodes[i].limits.buzzer_node != 0U) {
                any_node_bz_sounding = true;
            }
        }
    }
    net->gw_buzzer_sounding = (net->gw_buzzer_en && any_alarm) || any_node_bz_sounding;

    if (!s_model.demo_mode) {
        if (!net->gw_seen || (int32_t)(now_ms - net->last_gw_rx_ms) >= (int32_t)HMI_GW_TIMEOUT_MS) {
            net->state = HMI_NET_GW_LOST;
            s_gw_was_lost = true;
            if (prev_net != HMI_NET_GW_LOST && net->gw_seen) {
                alarm_log_push_locked(HMI_LOG_SEV_OFFLINE, 0U, "GW: Mất kết nối UART2");
            }
            return;
        }
    }

    if (net->mode == HMI_NET_MODE_OFF) {
        net->state = HMI_NET_OFFLINE_LOCAL;
        return;
    }

    const bool link_up = (net->active == HMI_NET_ACT_WIFI && net->wifi_ok) ||
                         (net->active == HMI_NET_ACT_4G && net->g4_ok);
    if (!link_up) {
        net->state = HMI_NET_CONNECTING;
        return;
    }
    if (net->mqtt_en && !net->mqtt_ok) {
        net->state = HMI_NET_MQTT_ERR;
        return;
    }
    net->state = (net->active == HMI_NET_ACT_4G) ? HMI_NET_4G_OK : HMI_NET_WIFI_OK;
    if (prev_net == HMI_NET_GW_LOST && !s_model.demo_mode) {
        alarm_log_push_locked(HMI_LOG_SEV_INFO, 0U,
                              net->state == HMI_NET_4G_OK ? "GW: Kết nối 4G ổn định" : "GW: Kết nối Wi-Fi ổn định");
    }
}

static void init_default_state_locked(void)
{
    memset(&s_model, 0, sizeof(s_model));
    for (uint8_t i = 0; i < HMI_NODE_COUNT; ++i) {
        s_model.nodes[i].id = (uint8_t)(i + 1U);
        s_model.nodes[i].provisioned = (i == 0U); /* Thuc te dang test 1 Node (Node 01) */
        hmi_limits_defaults(&s_model.nodes[i].limits);
        hmi_relay_defaults((uint8_t)(i + 1U), &s_model.nodes[i].relay);
        s_model.nodes[i].state = (i == 0U) ? HMI_NODE_WAIT : HMI_NODE_STANDBY;
    }
    s_model.net.mode = HMI_NET_MODE_AUTO;
    s_model.net.active = HMI_NET_ACT_NONE;
    s_model.net.mqtt_en = true;
    s_model.net.gw_buzzer_en = true;
    s_model.net.state = HMI_NET_GW_LOST;
    strlcpy(s_model.net.ssid, "--", sizeof(s_model.net.ssid));
    strlcpy(s_model.net.ip, "0.0.0.0", sizeof(s_model.net.ip));
    strlcpy(s_model.net.operator_name, "--", sizeof(s_model.net.operator_name));
    memset(&s_model.gw_env, 0, sizeof(s_model.gw_env));
    gw_limits_load_nvs(&s_model.gw_env.limits);
    energy_load_nvs();
    s_model.dark_theme = true; /* Mac dinh Phuong an 1: SCADA Midnight Slate (Nen Toi) */
    s_model.brightness_pct = brightness_load_nvs();
    s_model.revision = 1U;
}

esp_err_t hmi_model_init(void)
{
    if (s_mutex == NULL) {
        s_mutex = xSemaphoreCreateMutex();
    }
    if (s_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }
    lock_model();
    init_default_state_locked();
    unlock_model();
    return ESP_OK;
}

void hmi_model_get_snapshot(hmi_model_t *out)
{
    if (out == NULL) return;
    lock_model();
    *out = s_model;
    unlock_model();
}

uint32_t hmi_model_get_revision(void)
{
    uint32_t rev;
    lock_model();
    rev = s_model.revision;
    unlock_model();
    return rev;
}

static void touch_gw_alive_locked(uint32_t now_ms)
{
    s_model.net.gw_seen = true;
    s_model.net.last_gw_rx_ms = now_ms;
}

void hmi_model_apply_tlm(uint8_t node_id, uint16_t seq, uint16_t voltage_x10,
                         uint32_t current_ma, uint32_t power_mw, uint32_t energy_wh,
                         int16_t temp_x10, uint16_t hum_pct, uint8_t status,
                         bool has_rf, int16_t rssi, int16_t snr_x10, uint32_t now_ms)
{
    if (node_id < 1U || node_id > HMI_NODE_COUNT) return;
    lock_model();
    hmi_model_t *target = s_model.demo_mode ? &s_real_backup : &s_model;
    hmi_node_t *n = &target->nodes[node_id - 1U];
    n->provisioned = true;
    n->has_data = true;
    n->gw_reported_offline = false;
    n->seq = seq;
    n->voltage_x10 = voltage_x10;
    n->current_ma = current_ma;
    n->power_mw = power_mw;
    n->energy_wh = energy_wh;
    bool need_nvs_save = false;
    hmi_energy_day_t nvs_snap[HMI_ENERGY_DAYS];
    if (!s_energy_from_gw) {
        const uint8_t idx = (uint8_t)(node_id - 1U);
        const uint32_t today_ymd = current_ymd_or_zero();
        if (energy_sync_today_locked(today_ymd)) {
            need_nvs_save = true;
        }
        if (s_energy_has_last[idx]) {
            if (energy_wh > s_energy_last_wh[idx]) {
                const uint32_t delta = energy_wh - s_energy_last_wh[idx];
                if (delta < 50000U) {
                    s_energy_days[HMI_ENERGY_DAYS - 1U].wh[idx] += delta;
                    s_energy_unsaved_wh += delta;
                    if (s_energy_unsaved_wh >= 10U) { /* Luu NVS moi >= 0.01 kWh */
                        s_energy_unsaved_wh = 0U;
                        need_nvs_save = true;
                    }
                }
            }
        }
        s_energy_last_wh[idx] = energy_wh;
        s_energy_has_last[idx] = true;
        if (need_nvs_save) {
            memcpy(nvs_snap, s_energy_days, sizeof(nvs_snap));
        }
    }
    n->temp_x10 = temp_x10;
    n->hum_pct = hum_pct;
    n->status = status;
    if (has_rf) {
        n->has_rf = true;
        n->rssi = rssi;
        n->snr_x10 = snr_x10;
    }
    n->last_rx_ms = now_ms;
    target->net.gw_seen = true;
    target->net.last_gw_rx_ms = now_ms;
    if (!s_model.demo_mode) {
        eval_node_locked(n, now_ms);
        eval_net_and_buzzer_locked(now_ms);
        s_model.revision++;
    }
    unlock_model();
    if (need_nvs_save) {
        energy_save_nvs(nvs_snap);
    }
}

void hmi_model_apply_lim(uint8_t node_id, const hmi_node_limits_t *lim, uint32_t now_ms)
{
    if (node_id < 1U || node_id > HMI_NODE_COUNT || lim == NULL) return;
    hmi_node_limits_t clean = *lim;
    hmi_limits_clamp(&clean);

    lock_model();
    hmi_model_t *target = s_model.demo_mode ? &s_real_backup : &s_model;
    target->nodes[node_id - 1U].limits = clean;
    target->net.gw_buzzer_en = (clean.buzzer_gw != 0U);
    for (uint8_t i = 0; i < HMI_NODE_COUNT; ++i) {
        target->nodes[i].limits.buzzer_gw = clean.buzzer_gw;
    }
    target->net.gw_seen = true;
    target->net.last_gw_rx_ms = now_ms;
    if (!s_model.demo_mode) {
        eval_node_locked(&s_model.nodes[node_id - 1U], now_ms);
        eval_net_and_buzzer_locked(now_ms);
        s_model.revision++;
    }
    unlock_model();
}

void hmi_model_apply_relay(uint8_t node_id, hmi_relay_mode_t mode,
                           bool actual_on, bool tripped, bool auto_cut,
                           uint16_t on_min, uint16_t off_min, uint32_t now_ms)
{
    if (node_id < 1U || node_id > HMI_NODE_COUNT) return;
    hmi_relay_t clean = {
        .mode      = mode,
        .actual_on = actual_on,
        .tripped   = tripped,
        .auto_cut  = auto_cut,
        .on_min    = on_min,
        .off_min   = off_min,
    };
    hmi_relay_clamp(&clean);

    lock_model();
    hmi_model_t *target = s_model.demo_mode ? &s_real_backup : &s_model;
    const bool prev_trip = target->nodes[node_id - 1U].relay.tripped;
    target->nodes[node_id - 1U].relay = clean;
    target->net.gw_seen = true;
    target->net.last_gw_rx_ms = now_ms;
    if (!s_model.demo_mode) {
        if (clean.tripped && !prev_trip) {
            char msg[44];
            snprintf(msg, sizeof(msg), "N%02u: Đèn tự ngắt quá tải!", (unsigned)node_id);
            alarm_log_push_locked(HMI_LOG_SEV_ALARM, node_id, msg);
        }
        eval_net_and_buzzer_locked(now_ms);
        s_model.revision++;
    }
    unlock_model();
}

void hmi_model_apply_net(hmi_net_mode_t mode, hmi_net_active_t active,
                         bool wifi_ok, int16_t wifi_rssi,
                         bool g4_ok, uint8_t g4_csq,
                         bool mqtt_ok, bool gw_buzzer_en,
                         const char *ssid, const char *ip, const char *op,
                         bool has_mqtt_en, bool mqtt_en,
                         uint32_t now_ms)
{
    lock_model();
    hmi_model_t *target = s_model.demo_mode ? &s_real_backup : &s_model;
    hmi_net_info_t *net = &target->net;
    net->mode = (mode <= HMI_NET_MODE_AUTO) ? mode : HMI_NET_MODE_AUTO;
    net->active = (active <= HMI_NET_ACT_4G) ? active : HMI_NET_ACT_NONE;
    net->wifi_ok = wifi_ok;
    net->wifi_rssi = wifi_rssi;
    net->g4_ok = g4_ok;
    net->g4_csq = (g4_csq <= 31U) ? g4_csq : 0U;
    net->mqtt_ok = mqtt_ok;
    if (has_mqtt_en) {
        net->mqtt_en = mqtt_en;
    }
    net->gw_buzzer_en = gw_buzzer_en;
    for (uint8_t i = 0; i < HMI_NODE_COUNT; ++i) {
        target->nodes[i].limits.buzzer_gw = gw_buzzer_en ? 1U : 0U;
    }
    if (ssid != NULL && ssid[0] != '\0') {
        strlcpy(net->ssid, ssid, sizeof(net->ssid));
    }
    if (ip != NULL && ip[0] != '\0') {
        strlcpy(net->ip, ip, sizeof(net->ip));
    }
    if (op != NULL && op[0] != '\0') {
        strlcpy(net->operator_name, op, sizeof(net->operator_name));
    }
    net->gw_seen = true;
    net->last_gw_rx_ms = now_ms;
    if (!s_model.demo_mode) {
        touch_gw_alive_locked(now_ms);
        eval_net_and_buzzer_locked(now_ms);
        s_model.revision++;
    }
    unlock_model();
}

void hmi_model_apply_ack(const char *cmd, uint8_t id, uint8_t err, uint32_t now_ms)
{
    if (cmd == NULL) return;
    lock_model();
    strlcpy(s_model.last_ack.cmd, cmd, sizeof(s_model.last_ack.cmd));
    s_model.last_ack.id = id;
    s_model.last_ack.err = err;
    s_model.last_ack.rx_ms = now_ms;
    s_model.last_ack.counter++;
    if (strcmp(cmd, "WIFISCAN") == 0) {
        s_wifi_scan.scanning = false;
        s_wifi_scan.seq++;
    } else if (strcmp(cmd, "NODESYNC") == 0 && id >= 1U && id <= HMI_NODE_COUNT && err == 0U) {
        hmi_model_t *target = s_model.demo_mode ? &s_real_backup : &s_model;
        target->nodes[id - 1U].config_synced = true;
    }
    touch_gw_alive_locked(now_ms);
    eval_net_and_buzzer_locked(now_ms);
    s_model.revision++;
    unlock_model();
}

void hmi_model_apply_node_offline(uint8_t node_id, uint32_t now_ms)
{
    if (node_id < 1U || node_id > HMI_NODE_COUNT) return;
    lock_model();
    hmi_model_t *target = s_model.demo_mode ? &s_real_backup : &s_model;
    hmi_node_t *n = &target->nodes[node_id - 1U];
    n->provisioned = true;
    n->gw_reported_offline = true;
    target->net.gw_seen = true;
    target->net.last_gw_rx_ms = now_ms;
    if (!s_model.demo_mode) {
        eval_node_locked(n, now_ms);
        eval_net_and_buzzer_locked(now_ms);
        s_model.revision++;
    }
    unlock_model();
}

void hmi_model_apply_time(int64_t epoch_sec, uint32_t now_ms)
{
    if (epoch_sec < HMI_MIN_VALID_EPOCH) return;
    struct timeval tv = {
        .tv_sec = (time_t)epoch_sec,
        .tv_usec = 0,
    };
    (void)settimeofday(&tv, NULL);

    struct tm ti = {0};
    time_t now_s = (time_t)epoch_sec;
    localtime_r(&now_s, &ti);
    ESP_LOGI(TAG, "HMI internal RTC synced from GW (GMT+7): %04d-%02d-%02d %02d:%02d:%02d",
             ti.tm_year + 1900, ti.tm_mon + 1, ti.tm_mday,
             ti.tm_hour, ti.tm_min, ti.tm_sec);

    lock_model();
    s_model.net.time_valid = true;
    if (s_has_backup) {
        s_real_backup.net.time_valid = true;
    }
    /* Tu dong bu lai moc ngay/gio chinh xac cho cac su kien xay ra truoc khi nhan goi TIME */
    const uint32_t cur_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    for (uint8_t i = 0; i < s_alarm_log_count; ++i) {
        const uint8_t idx = (uint8_t)((s_alarm_log_head + HMI_ALARM_LOG_MAX - 1U - i) % HMI_ALARM_LOG_MAX);
        if (s_alarm_log[idx].epoch_s == 0LL) {
            const uint32_t age_s = (cur_ms >= s_alarm_log[idx].uptime_ms)
                                       ? ((cur_ms - s_alarm_log[idx].uptime_ms) / 1000U)
                                       : 0U;
            s_alarm_log[idx].epoch_s = epoch_sec - (int64_t)age_s;
        }
    }
    touch_gw_alive_locked(now_ms);
    eval_net_and_buzzer_locked(now_ms);
    s_model.revision++;
    unlock_model();
}

bool hmi_model_get_local_time(struct tm *out_tm)
{
    if (out_tm == NULL) return false;
    const time_t now_s = time(NULL);
    if ((int64_t)now_s < HMI_MIN_VALID_EPOCH) {
        return false;
    }
    localtime_r(&now_s, out_tm);
    return true;
}

void hmi_model_begin_wifi_scan(bool demo_mode)
{
    lock_model();
    memset(s_wifi_scan.aps, 0, sizeof(s_wifi_scan.aps));
    s_wifi_scan.count = 0U;
    if (demo_mode) {
        static const char *demo_ssids[4] = {
            "IoT_Lab_2.4G", "FPT_Home_5G", "VNPT_Office", "ESP_Gateway_AP"
        };
        static const int16_t demo_rssis[4] = { -48, -59, -67, -75 };
        s_wifi_scan.scanning = false;
        s_wifi_scan.count = 4U;
        for (uint8_t i = 0; i < 4U; ++i) {
            strlcpy(s_wifi_scan.aps[i].ssid, demo_ssids[i], sizeof(s_wifi_scan.aps[i].ssid));
            s_wifi_scan.aps[i].rssi = demo_rssis[i];
        }
    } else {
        s_wifi_scan.scanning = true;
    }
    s_wifi_scan.seq++;
    s_model.revision++;
    unlock_model();
}

void hmi_model_apply_ap(uint8_t idx, uint8_t total, int16_t rssi, const char *ssid, uint32_t now_ms)
{
    lock_model();
    if (total == 0U) {
        s_wifi_scan.count = 0U;
        s_wifi_scan.scanning = false;
    } else if (idx < HMI_WIFI_SCAN_MAX && ssid != NULL && ssid[0] != '\0') {
        if (idx == 0U) {
            memset(s_wifi_scan.aps, 0, sizeof(s_wifi_scan.aps));
            s_wifi_scan.count = 0U;
        }
        strlcpy(s_wifi_scan.aps[idx].ssid, ssid, sizeof(s_wifi_scan.aps[idx].ssid));
        s_wifi_scan.aps[idx].rssi = rssi;
        if ((uint8_t)(idx + 1U) > s_wifi_scan.count) {
            s_wifi_scan.count = (uint8_t)(idx + 1U);
        }
        if ((uint8_t)(idx + 1U) >= total || (uint8_t)(idx + 1U) >= HMI_WIFI_SCAN_MAX) {
            s_wifi_scan.scanning = false;
        }
    }
    s_wifi_scan.seq++;
    touch_gw_alive_locked(now_ms);
    s_model.revision++;
    unlock_model();
}

void hmi_model_get_wifi_scan(hmi_wifi_scan_t *out)
{
    if (out == NULL) return;
    lock_model();
    *out = s_wifi_scan;
    unlock_model();
}

void hmi_model_set_local_limits(uint8_t node_id, const hmi_node_limits_t *lim, uint32_t now_ms)
{
    if (node_id < 1U || node_id > HMI_NODE_COUNT || lim == NULL) return;
    hmi_node_limits_t clean = *lim;
    hmi_limits_clamp(&clean);

    lock_model();
    s_model.nodes[node_id - 1U].limits = clean;
    s_model.nodes[node_id - 1U].config_synced = s_model.demo_mode;
    s_model.net.gw_buzzer_en = (clean.buzzer_gw != 0U);
    for (uint8_t i = 0; i < HMI_NODE_COUNT; ++i) {
        s_model.nodes[i].limits.buzzer_gw = clean.buzzer_gw;
    }
    eval_node_locked(&s_model.nodes[node_id - 1U], now_ms);
    eval_net_and_buzzer_locked(now_ms);
    if (s_model.demo_mode) {
        strlcpy(s_model.last_ack.cmd, "SET", sizeof(s_model.last_ack.cmd));
        s_model.last_ack.id = node_id;
        s_model.last_ack.err = 0U;
        s_model.last_ack.rx_ms = now_ms;
        s_model.last_ack.counter++;
    }
    s_model.revision++;
    unlock_model();
}

void hmi_model_set_local_relay(uint8_t node_id, const hmi_relay_t *r, uint32_t now_ms)
{
    if (node_id < 1U || node_id > HMI_NODE_COUNT || r == NULL) return;
    hmi_relay_t clean = *r;
    hmi_relay_clamp(&clean);

    lock_model();
    hmi_relay_t *dst = &s_model.nodes[node_id - 1U].relay;
    dst->mode     = clean.mode;
    dst->auto_cut = clean.auto_cut;
    dst->on_min   = clean.on_min;
    dst->off_min  = clean.off_min;
    dst->tripped  = false;
    if (clean.mode == HMI_RELAY_OFF) {
        dst->actual_on = false;
    } else if (clean.mode == HMI_RELAY_ON) {
        dst->actual_on = true;
    } else if (s_model.demo_mode) {
        dst->actual_on = true;
    }
    if (s_model.demo_mode) {
        strlcpy(s_model.last_ack.cmd, "RLYSET", sizeof(s_model.last_ack.cmd));
        s_model.last_ack.id = node_id;
        s_model.last_ack.err = 0U;
        s_model.last_ack.rx_ms = now_ms;
        s_model.last_ack.counter++;
    }
    s_model.revision++;
    unlock_model();
}

void hmi_model_set_local_net(hmi_net_mode_t mode, bool mqtt_en, bool gw_bz,
                             hmi_net_action_t action, uint32_t now_ms)
{
    lock_model();
    const bool prev_bz = s_model.net.gw_buzzer_en;
    const bool mute_req = (action == HMI_NET_ACTION_MUTE_BUZZER);
    s_model.net.mode = mode;
    s_model.net.mqtt_en = mqtt_en;
    s_model.net.gw_buzzer_en = mute_req ? false : gw_bz;
    const bool unmute_req = (!mute_req && s_model.net.gw_buzzer_en && !prev_bz);
    for (uint8_t i = 0; i < HMI_NODE_COUNT; ++i) {
        s_model.nodes[i].limits.buzzer_gw = s_model.net.gw_buzzer_en ? 1U : 0U;
        if (mute_req) {
            s_model.nodes[i].limits.buzzer_node = 0U;
        } else if (unmute_req) {
            s_model.nodes[i].limits.buzzer_node = 1U;
        }
    }

    if (s_model.demo_mode) {
        if (mode == HMI_NET_MODE_OFF) {
            s_model.net.active = HMI_NET_ACT_NONE;
            s_model.net.wifi_ok = false;
            s_model.net.g4_ok = false;
            s_model.net.mqtt_ok = false;
            strlcpy(s_model.net.ip, "0.0.0.0", sizeof(s_model.net.ip));
        } else if (mode == HMI_NET_MODE_4G) {
            s_model.net.active = HMI_NET_ACT_4G;
            s_model.net.wifi_ok = false;
            s_model.net.g4_ok = true;
            s_model.net.g4_csq = 23U;
            s_model.net.mqtt_ok = mqtt_en;
            strlcpy(s_model.net.ip, "10.24.8.12", sizeof(s_model.net.ip));
        } else {
            s_model.net.active = HMI_NET_ACT_WIFI;
            s_model.net.wifi_ok = true;
            s_model.net.wifi_rssi = -56;
            s_model.net.g4_ok = true;
            s_model.net.g4_csq = 22U;
            s_model.net.mqtt_ok = mqtt_en;
            strlcpy(s_model.net.ip, "192.168.1.45", sizeof(s_model.net.ip));
        }
        strlcpy(s_model.last_ack.cmd, "NETSET", sizeof(s_model.last_ack.cmd));
        s_model.last_ack.id = 0U;
        s_model.last_ack.err = 0U;
        s_model.last_ack.rx_ms = now_ms;
        s_model.last_ack.counter++;
    }
    eval_net_and_buzzer_locked(now_ms);
    s_model.revision++;
    unlock_model();
}

void hmi_model_set_local_wifi_ssid(const char *ssid)
{
    if (ssid == NULL || ssid[0] == '\0') return;
    lock_model();
    strlcpy(s_model.net.ssid, ssid, sizeof(s_model.net.ssid));
    s_model.revision++;
    unlock_model();
}

static void populate_demo_step_locked(uint32_t now_ms)
{
    const uint32_t s = s_demo_step;

    /* NODE 01: AN TOAN - dao dong nhe moi 2s */
    hmi_node_t *n1 = &s_model.nodes[0];
    n1->provisioned = true;
    n1->has_data = true;
    n1->seq = (uint16_t)(100U + s);
    n1->voltage_x10 = (uint16_t)(2225U + (s % 5U) * 12U);
    n1->current_ma = 2250U + (s % 4U) * 140U;
    n1->power_mw = (uint32_t)n1->voltage_x10 * n1->current_ma / 10U;
    n1->energy_wh = 12480U + s * 3U;
    n1->temp_x10 = (int16_t)(312 + (int16_t)(s % 4U) * 4);
    n1->hum_pct = (uint16_t)(65U + (s % 4U));
    n1->status = 0x00U;
    n1->has_rf = true;
    n1->rssi = (int16_t)(-67 - (int16_t)(s % 4U));
    n1->snr_x10 = 85;
    n1->last_rx_ms = now_ms;

    /* NODE 02: GAN NGUONG (238..241 V / 250 V = ~96%) */
    hmi_node_t *n2 = &s_model.nodes[1];
    n2->provisioned = true;
    n2->has_data = true;
    n2->seq = (uint16_t)(60U + s);
    n2->voltage_x10 = (uint16_t)(2380U + (s % 3U) * 15U);
    n2->current_ma = 8800U;
    n2->power_mw = (uint32_t)n2->voltage_x10 * n2->current_ma / 10U;
    n2->energy_wh = 28750U + s * 6U;
    n2->temp_x10 = 445;
    n2->hum_pct = 76U;
    n2->status = 0x00U;
    n2->has_rf = true;
    n2->rssi = -76;
    n2->snr_x10 = 62;
    n2->last_rx_ms = now_ms;

    /* NODE 03: CANH BAO (qua dong 11.8A & qua nhiet 54.5C) */
    hmi_node_t *n3 = &s_model.nodes[2];
    n3->provisioned = true;
    n3->has_data = true;
    n3->seq = (uint16_t)(42U + s);
    n3->voltage_x10 = 2285U;
    n3->current_ma = 11800U + (s % 3U) * 200U;
    n3->power_mw = (uint32_t)n3->voltage_x10 * n3->current_ma / 10U;
    n3->energy_wh = 54210U + s * 9U;
    n3->temp_x10 = 545;
    n3->hum_pct = 80U;
    n3->status = 0x00U;
    n3->has_rf = true;
    n3->rssi = -81;
    n3->snr_x10 = 45;
    n3->last_rx_ms = now_ms;

    /* NODE 04: luan phien OFFLINE va LOI CAM BIEN (DHT11) moi 4 buoc (8s) */
    hmi_node_t *n4 = &s_model.nodes[3];
    n4->provisioned = true;
    n4->has_data = true;
    n4->voltage_x10 = 2205U;
    n4->current_ma = 1450U;
    n4->power_mw = 319000U;
    n4->energy_wh = 6120U;
    n4->temp_x10 = 0;
    n4->hum_pct = 0U;
    n4->has_rf = true;
    n4->rssi = -92;
    n4->snr_x10 = -20;
    if (((s / 4U) & 1U) == 0U) {
        n4->seq = (uint16_t)(18U + s);
        n4->status = HMI_ST_DHT_ERR;
        n4->last_rx_ms = now_ms;
    } else {
        n4->status = 0x00U;
        n4->last_rx_ms = (now_ms > 42000U) ? (now_ms - 42000U) : 0U;
    }

    /* Gateway DHT demo (mo phong nhiet do/do am tu Gateway) */
    s_model.gw_env.has_dht = true;
    s_model.gw_env.temp_x10 = (int16_t)(320 + (int16_t)(s % 5U) * 5);
    s_model.gw_env.hum_pct = (uint16_t)(62U + (s % 4U));
    s_model.gw_env.status = 0x00U;
    eval_gw_env_locked(&s_model.gw_env);

    for (uint8_t i = 0; i < HMI_NODE_COUNT; ++i) {
        eval_node_locked(&s_model.nodes[i], now_ms);
    }
    eval_net_and_buzzer_locked(now_ms);
    s_model.revision++;
}

void hmi_model_set_demo_mode(bool enable, uint32_t now_ms)
{
    lock_model();
    if (enable == s_model.demo_mode) {
        unlock_model();
        return;
    }
    if (enable) {
        s_real_backup = s_model;
        s_has_backup = true;
        s_model.demo_mode = true;
        s_demo_step = 0U;
        s_last_demo_ms = now_ms;
        s_model.net.mode = HMI_NET_MODE_AUTO;
        s_model.net.active = HMI_NET_ACT_WIFI;
        s_model.net.wifi_ok = true;
        s_model.net.wifi_rssi = -58;
        s_model.net.g4_ok = true;
        s_model.net.g4_csq = 22U;
        s_model.net.mqtt_en = true;
        s_model.net.mqtt_ok = true;
        s_model.net.gw_buzzer_en = true;
        s_model.net.gw_seen = true;
        s_model.net.last_gw_rx_ms = now_ms;
        strlcpy(s_model.net.ssid, "Nha_WiFi", sizeof(s_model.net.ssid));
        strlcpy(s_model.net.ip, "192.168.1.45", sizeof(s_model.net.ip));
        strlcpy(s_model.net.operator_name, "Viettel", sizeof(s_model.net.operator_name));
        /* Demo trang thai Relay: N1/N2 bat theo lich, N3 tu ngat qua tai, N4 tat */
        s_model.nodes[0].relay.mode = HMI_RELAY_AUTO; s_model.nodes[0].relay.actual_on = true;  s_model.nodes[0].relay.tripped = false;
        s_model.nodes[1].relay.mode = HMI_RELAY_AUTO; s_model.nodes[1].relay.actual_on = true;  s_model.nodes[1].relay.tripped = false;
        s_model.nodes[2].relay.mode = HMI_RELAY_AUTO; s_model.nodes[2].relay.actual_on = false; s_model.nodes[2].relay.tripped = true;
        s_model.nodes[3].relay.mode = HMI_RELAY_OFF;  s_model.nodes[3].relay.actual_on = false; s_model.nodes[3].relay.tripped = false;
        populate_demo_step_locked(now_ms);
    } else {
        const bool keep_dark = s_model.dark_theme;
        const uint8_t keep_bl = s_model.brightness_pct;
        if (s_has_backup) {
            s_model = s_real_backup;
        } else {
            init_default_state_locked();
        }
        s_model.demo_mode = false;
        s_model.dark_theme = keep_dark;
        s_model.brightness_pct = keep_bl;
        for (uint8_t i = 0; i < HMI_NODE_COUNT; ++i) {
            eval_node_locked(&s_model.nodes[i], now_ms);
        }
        eval_net_and_buzzer_locked(now_ms);
        s_model.revision++;
    }
    unlock_model();
}

void hmi_model_set_gw_limits(const hmi_gw_limits_t *lim)
{
    if (lim == NULL) return;
    hmi_gw_limits_t copy = *lim;
    hmi_gw_limits_clamp(&copy);
    lock_model();
    s_model.gw_env.limits = copy;
    eval_gw_env_locked(&s_model.gw_env);
    if (s_has_backup) {
        s_real_backup.gw_env.limits = copy;
        eval_gw_env_locked(&s_real_backup.gw_env);
    }
    s_model.revision++;
    unlock_model();
    gw_limits_save_nvs(&copy);
}

void hmi_model_apply_gw_env(int16_t temp_x10, uint16_t hum_pct, uint8_t status, uint32_t now_ms)
{
    lock_model();
    hmi_model_t *target = s_model.demo_mode ? &s_real_backup : &s_model;
    target->gw_env.has_dht = true;
    target->gw_env.temp_x10 = temp_x10;
    target->gw_env.hum_pct = hum_pct;
    target->gw_env.status = status;
    eval_gw_env_locked(&target->gw_env);
    target->net.gw_seen = true;
    target->net.last_gw_rx_ms = now_ms;
    if (!s_model.demo_mode) {
        s_model.revision++;
    }
    unlock_model();
}

void hmi_model_set_dark_theme(bool dark)
{
    lock_model();
    if (s_model.dark_theme != dark) {
        s_model.dark_theme = dark;
        s_model.revision++;
    }
    unlock_model();
}

void hmi_model_set_brightness(uint8_t pct)
{
    pct = clamp_brightness_pct(pct);
    bool changed = false;
    lock_model();
    if (s_model.brightness_pct != pct) {
        s_model.brightness_pct = pct;
        s_model.revision++;
        changed = true;
    }
    unlock_model();
    if (changed) {
        brightness_save_nvs(pct);
    }
}

uint8_t hmi_model_get_alarm_log(hmi_alarm_log_entry_t *out, uint8_t max_entries)
{
    if (out == NULL || max_entries == 0U) return 0U;
    uint8_t copied = 0U;
    lock_model();
    const uint8_t total = (s_alarm_log_count < max_entries) ? s_alarm_log_count : max_entries;
    for (uint8_t i = 0; i < total; ++i) {
        /* Moi nhat dung dau (reverse ring buffer traversal) */
        const uint8_t idx = (uint8_t)((s_alarm_log_head + HMI_ALARM_LOG_MAX - 1U - i) % HMI_ALARM_LOG_MAX);
        out[i] = s_alarm_log[idx];
    }
    copied = total;
    unlock_model();
    return copied;
}

void hmi_model_clear_alarm_log(void)
{
    lock_model();
    memset(s_alarm_log, 0, sizeof(s_alarm_log));
    s_alarm_log_head = 0U;
    s_alarm_log_count = 0U;
    s_model.alarm_log_count = 0U;
    s_model.alarm_log_seq++;
    s_model.revision++;
    unlock_model();
}

void hmi_model_clear_alarm_log_source(uint8_t source_id)
{
    if (source_id == 0U) {
        hmi_model_clear_alarm_log();
        return;
    }
    static hmi_alarm_log_entry_t s_kept[HMI_ALARM_LOG_MAX];
    lock_model();
    uint8_t kept_cnt = 0U;
    /* Duyet tu cu nhat -> moi nhat de giu nguyen thu tu ring buffer */
    const uint8_t oldest = (s_alarm_log_count < HMI_ALARM_LOG_MAX) ? 0U : s_alarm_log_head;
    for (uint8_t i = 0U; i < s_alarm_log_count; ++i) {
        const uint8_t idx = (uint8_t)((oldest + i) % HMI_ALARM_LOG_MAX);
        if (s_alarm_log[idx].source_id != source_id) {
            s_kept[kept_cnt++] = s_alarm_log[idx];
        }
    }
    memset(s_alarm_log, 0, sizeof(s_alarm_log));
    for (uint8_t i = 0U; i < kept_cnt; ++i) {
        s_alarm_log[i] = s_kept[i];
    }
    s_alarm_log_head = (uint8_t)(kept_cnt % HMI_ALARM_LOG_MAX);
    s_alarm_log_count = kept_cnt;
    s_model.alarm_log_count = kept_cnt;
    s_model.alarm_log_seq++;
    s_model.revision++;
    unlock_model();
}

void hmi_model_get_energy_7d(hmi_energy_7d_t *out)
{
    if (out == NULL) return;
    memset(out, 0, sizeof(*out));
    lock_model();
    for (uint8_t i = 0U; i < HMI_NODE_COUNT; ++i) {
        out->cum_wh[i] = s_model.nodes[i].has_data ? s_model.nodes[i].energy_wh : 0U;
    }
    const time_t now_s = time(NULL);
    if ((int64_t)now_s >= HMI_MIN_VALID_EPOCH) {
        for (uint8_t d = 0U; d < HMI_ENERGY_DAYS; ++d) {
            const int days_ago = (int)(HMI_ENERGY_DAYS - 1U - d);
            const time_t ts = now_s - (time_t)days_ago * 86400;
            struct tm ti = {0};
            localtime_r(&ts, &ti);
            const uint32_t ymd = tm_to_ymd(&ti);
            out->days[d].yyyymmdd = ymd;
            for (uint8_t k = 0U; k < HMI_ENERGY_DAYS; ++k) {
                if (s_energy_days[k].yyyymmdd == ymd) {
                    memcpy(out->days[d].wh, s_energy_days[k].wh, sizeof(out->days[d].wh));
                    break;
                }
            }
        }
    } else {
        memcpy(out->days, s_energy_days, sizeof(out->days));
    }
    unlock_model();
}

void hmi_model_apply_kwh(uint8_t idx, uint32_t ymd, const uint32_t wh[HMI_NODE_COUNT], uint32_t now_ms)
{
    if (idx >= HMI_ENERGY_DAYS || wh == NULL) return;
    hmi_energy_day_t nvs_snap[HMI_ENERGY_DAYS];
    bool need_nvs = false;
    lock_model();
    s_energy_from_gw = true;
    const bool changed = (s_energy_days[idx].yyyymmdd != ymd) ||
                         (memcmp(s_energy_days[idx].wh, wh, sizeof(s_energy_days[idx].wh)) != 0);
    s_energy_days[idx].yyyymmdd = ymd;
    memcpy(s_energy_days[idx].wh, wh, sizeof(s_energy_days[idx].wh));
    s_model.net.gw_seen = true;
    s_model.net.last_gw_rx_ms = now_ms;
    if (changed) {
        s_model.revision++;
        if (idx == HMI_ENERGY_DAYS - 1U) {
            memcpy(nvs_snap, s_energy_days, sizeof(nvs_snap));
            need_nvs = true;
        }
    }
    unlock_model();
    if (need_nvs) {
        energy_save_nvs(nvs_snap);
    }
}

bool hmi_model_tick(uint32_t now_ms)
{
    bool recovered_gw = false;
    lock_model();
    if (s_model.demo_mode) {
        if ((uint32_t)(now_ms - s_last_demo_ms) >= 2000U) {
            s_last_demo_ms = now_ms;
            s_demo_step++;
            populate_demo_step_locked(now_ms);
        }
    } else {
        bool changed = false;
        for (uint8_t i = 0; i < HMI_NODE_COUNT; ++i) {
            const hmi_node_state_t prev = s_model.nodes[i].state;
            eval_node_locked(&s_model.nodes[i], now_ms);
            if (s_model.nodes[i].state != prev) {
                changed = true;
            }
        }
        const hmi_net_state_t prev_net = s_model.net.state;
        const bool was_lost = s_gw_was_lost;
        eval_net_and_buzzer_locked(now_ms);
        if (was_lost && s_model.net.state != HMI_NET_GW_LOST) {
            s_gw_was_lost = false;
            recovered_gw = true;
        }
        if (s_model.net.state != prev_net || changed) {
            s_model.revision++;
        }
    }
    unlock_model();
    return recovered_gw;
}

bool hmi_model_is_gw_connected(void)
{
    bool ok = false;
    lock_model();
    ok = s_model.net.gw_seen && (s_model.net.state != HMI_NET_GW_LOST);
    unlock_model();
    return ok;
}

const char *hmi_node_state_label(hmi_node_state_t st)
{
    switch (st) {
    case HMI_NODE_ONLINE:     return "ON";
    case HMI_NODE_WARNING:    return "Gần ngưỡng";
    case HMI_NODE_ALARM:      return "Cảnh báo";
    case HMI_NODE_SENSOR_ERR: return "Lỗi CB";
    case HMI_NODE_STANDBY:
    case HMI_NODE_WAIT:
    case HMI_NODE_OFFLINE:
    default:                  return "OFF";
    }
}

const char *hmi_net_state_label(hmi_net_state_t st)
{
    switch (st) {
    case HMI_NET_WIFI_OK:       return "Wi-Fi OK";
    case HMI_NET_4G_OK:         return "4G OK";
    case HMI_NET_CONNECTING:    return "Đang nối...";
    case HMI_NET_MQTT_ERR:      return "Lỗi MQTT";
    case HMI_NET_OFFLINE_LOCAL: return "Nội bộ";
    case HMI_NET_GW_LOST:       return "Mất GW";
    default:                    return "--";
    }
}

const char *hmi_net_mode_label(hmi_net_mode_t mode)
{
    switch (mode) {
    case HMI_NET_MODE_OFF:  return "Tắt";
    case HMI_NET_MODE_WIFI: return "Wi-Fi";
    case HMI_NET_MODE_4G:   return "4G";
    case HMI_NET_MODE_AUTO: return "Tự động";
    default:                return "--";
    }
}
