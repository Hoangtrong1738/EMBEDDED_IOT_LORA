#include "hmi_proto.h"
#include "board_config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/uart.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "hmi_proto";

#define LINE_BUF_SIZE       256U
#define MAX_CSV_FIELDS      16U

static SemaphoreHandle_t s_tx_mutex = NULL;
static bool s_uart_ready = false;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static uint8_t xor_checksum(const char *s, size_t len)
{
    uint8_t x = 0U;
    for (size_t i = 0; i < len; ++i) {
        x ^= (uint8_t)s[i];
    }
    return x;
}

static bool strip_and_verify_checksum(char *buf)
{
    char *star = strrchr(buf, '*');
    if (star == NULL) {
        return true; /* Cho phep khong checksum de tuong thich ban tin don gian */
    }
    if (!isxdigit((unsigned char)star[1]) || !isxdigit((unsigned char)star[2]) ||
        star[3] != '\0') {
        return false;
    }
    const unsigned long expected = strtoul(star + 1, NULL, 16);
    const uint8_t actual = xor_checksum(buf, (size_t)(star - buf));
    if ((uint8_t)expected != actual) {
        ESP_LOGW(TAG, "Checksum mismatch: got 0x%02X expected 0x%02X",
                 (unsigned)actual, (unsigned)expected);
        return false;
    }
    *star = '\0';
    return true;
}

static int split_csv(char *buf, char *fields[], int max_fields)
{
    int count = 0;
    char *p = buf;
    while (count < max_fields) {
        fields[count++] = p;
        char *comma = strchr(p, ',');
        if (comma == NULL) {
            break;
        }
        *comma = '\0';
        p = comma + 1;
    }
    return count;
}

/* Parse so nguyen hoac 1 chu so thap phan thanh gia tri x10 (vd "224" -> 2240, "224.5" -> 2245) */
static int32_t parse_scaled_x10(const char *s)
{
    if (s == NULL || *s == '\0') return 0;
    bool neg = false;
    if (*s == '-') {
        neg = true;
        s++;
    } else if (*s == '+') {
        s++;
    }
    char *end = NULL;
    long whole = strtol(s, &end, 10);
    long frac = 0;
    if (end != NULL && *end == '.') {
        if (isdigit((unsigned char)end[1])) {
            frac = end[1] - '0';
        }
    }
    int32_t res = (int32_t)(whole * 10L + frac);
    return neg ? -res : res;
}

static void sanitize_field(char *dst, size_t dst_sz, const char *src)
{
    if (dst_sz == 0U) return;
    size_t j = 0U;
    if (src != NULL) {
        for (size_t i = 0; src[i] != '\0' && j + 1U < dst_sz; ++i) {
            char c = src[i];
            if (c == ',' || c == '\r' || c == '\n' || c == '*') {
                continue;
            }
            dst[j++] = c;
        }
    }
    dst[j] = '\0';
}

static esp_err_t send_line_raw(const char *payload)
{
    if (!s_uart_ready || payload == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    char frame[LINE_BUF_SIZE];
    const size_t plen = strlen(payload);
    const uint8_t cs = xor_checksum(payload, plen);
    const int n = snprintf(frame, sizeof(frame), "%s*%02X\r\n", payload, (unsigned)cs);
    if (n < 0 || (size_t)n >= sizeof(frame)) {
        return ESP_ERR_INVALID_SIZE;
    }

    if (s_tx_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTake(s_tx_mutex, pdMS_TO_TICKS(100)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    const int written = uart_write_bytes(HMI_UART_NUM, frame, (size_t)n);
    (void)xSemaphoreGive(s_tx_mutex);
    if (written != n) {
        ESP_LOGW(TAG, "UART2 short write: %d/%d", written, n);
        return ESP_FAIL;
    }
    ESP_LOGD(TAG, "TX: %s", payload);
    return ESP_OK;
}

esp_err_t hmi_proto_send_sync(void)
{
    return send_line_raw("SYNC");
}

esp_err_t hmi_proto_send_set(uint8_t node_id, const hmi_node_limits_t *lim)
{
    if (node_id < 1U || node_id > HMI_NODE_COUNT || lim == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    hmi_node_limits_t c = *lim;
    hmi_limits_clamp(&c);
    char buf[128];
    snprintf(buf, sizeof(buf), "SET,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u",
             (unsigned)node_id, (unsigned)c.period_s, (unsigned)c.volt_max,
             (unsigned)c.amp_max_x10, (unsigned)c.watt_max,
             (unsigned)c.temp_max, (unsigned)c.hum_max,
             (unsigned)c.en_mask, (unsigned)c.buzzer_node, (unsigned)c.buzzer_gw);
    ESP_LOGI(TAG, "HMI TX: %s", buf);
    return send_line_raw(buf);
}

esp_err_t hmi_proto_send_rlyset(uint8_t node_id, const hmi_relay_t *relay)
{
    if (node_id < 1U || node_id > HMI_NODE_COUNT || relay == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    hmi_relay_t c = *relay;
    hmi_relay_clamp(&c);
    char buf[96];
    snprintf(buf, sizeof(buf), "RLYSET,%u,%u,%u,%u,%u",
             (unsigned)node_id, (unsigned)c.mode,
             c.auto_cut ? 1U : 0U,
             (unsigned)c.on_min, (unsigned)c.off_min);
    ESP_LOGI(TAG, "HMI TX: %s", buf);
    return send_line_raw(buf);
}

esp_err_t hmi_proto_send_gwset(const hmi_gw_limits_t *lim)
{
    if (lim == NULL) return ESP_ERR_INVALID_ARG;
    hmi_gw_limits_t c = *lim;
    hmi_gw_limits_clamp(&c);
    char buf[64];
    snprintf(buf, sizeof(buf), "GWSET,%u,%u,%u,0x%02X",
             (unsigned)c.period_s, (unsigned)c.temp_max,
             (unsigned)c.hum_max, (unsigned)c.en_mask);
    ESP_LOGI(TAG, "HMI TX: %s", buf);
    return send_line_raw(buf);
}

esp_err_t hmi_proto_send_netset(hmi_net_mode_t mode, bool mqtt_en, bool gw_bz,
                                hmi_net_action_t action)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "NETSET,%u,%u,%u,%u",
             (unsigned)mode, mqtt_en ? 1U : 0U, gw_bz ? 1U : 0U, (unsigned)action);
    ESP_LOGI(TAG, "HMI TX: %s", buf);
    return send_line_raw(buf);
}

esp_err_t hmi_proto_send_wifiset(const char *ssid, const char *pass)
{
    if (ssid == NULL || ssid[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    char s_clean[33];
    char p_clean[65];
    sanitize_field(s_clean, sizeof(s_clean), ssid);
    sanitize_field(p_clean, sizeof(p_clean), pass ? pass : "");
    if (s_clean[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    char buf[128];
    snprintf(buf, sizeof(buf), "WIFISET,%s,%s", s_clean, p_clean);
    return send_line_raw(buf);
}

esp_err_t hmi_proto_send_wifiscan(void)
{
    return send_line_raw("WIFISCAN");
}

esp_err_t hmi_proto_send_alarm_clear(uint8_t src)
{
    char buf[24];
    snprintf(buf, sizeof(buf), "ALMCLEAR,%u", (unsigned)src);
    ESP_LOGI(TAG, "HMI TX: %s", buf);
    return send_line_raw(buf);
}

bool hmi_proto_process_line(const char *line, uint32_t t_ms)
{
    if (line == NULL || line[0] == '\0') return false;

    char buf[LINE_BUF_SIZE];
    strlcpy(buf, line, sizeof(buf));
    /* Bo \r \n cuoi chuoi */
    size_t len = strlen(buf);
    while (len > 0U && (buf[len - 1U] == '\r' || buf[len - 1U] == '\n' || buf[len - 1U] == ' ')) {
        buf[--len] = '\0';
    }
    if (len == 0U) return false;
    if (!strip_and_verify_checksum(buf)) {
        return false;
    }

    char *f[MAX_CSV_FIELDS];
    const int n = split_csv(buf, f, (int)MAX_CSV_FIELDS);
    if (n < 2) return false;

    /* TLM,<id>,<seq>,<v>,<ma>,<mw>,<wh>,<t>,<h>,<st>[,<rssi>,<snr>] */
    if (strcmp(f[0], "TLM") == 0 && n >= 10) {
        const uint8_t id = (uint8_t)strtoul(f[1], NULL, 10);
        const uint16_t seq = (uint16_t)strtoul(f[2], NULL, 10);
        const uint16_t v_x10 = (uint16_t)parse_scaled_x10(f[3]);
        const uint32_t ma = (uint32_t)strtoul(f[4], NULL, 10);
        const uint32_t mw = (uint32_t)strtoul(f[5], NULL, 10);
        const uint32_t wh = (uint32_t)strtoul(f[6], NULL, 10);
        const int16_t t_x10 = (int16_t)parse_scaled_x10(f[7]);
        const uint16_t hum = (uint16_t)strtoul(f[8], NULL, 10);
        const uint8_t st = (uint8_t)strtoul(f[9], NULL, 0);
        bool has_rf = false;
        int16_t rssi = 0;
        int16_t snr_x10 = 0;
        if (n >= 12) {
            has_rf = true;
            rssi = (int16_t)strtol(f[10], NULL, 10);
            snr_x10 = (int16_t)parse_scaled_x10(f[11]);
        }
        ESP_LOGD(TAG, "GW TLM: node=%u seq=%u V=%.1f A=%.2f W=%.0f T=%.1f H=%u st=0x%02X rssi=%d",
                 (unsigned)id, (unsigned)seq, v_x10 / 10.0f, ma / 1000.0f,
                 mw / 1000.0f, t_x10 / 10.0f, (unsigned)hum, (unsigned)st, (int)rssi);
        hmi_model_apply_tlm(id, seq, v_x10, ma, mw, wh, t_x10, hum, st,
                            has_rf, rssi, snr_x10, t_ms);
        return true;
    }

    /* KWH,<idx>,<yyyymmdd>,<wh1>,<wh2>,<wh3>,<wh4> */
    if (strcmp(f[0], "KWH") == 0 && n >= 7) {
        const uint8_t idx = (uint8_t)strtoul(f[1], NULL, 10);
        const uint32_t ymd = (uint32_t)strtoul(f[2], NULL, 10);
        uint32_t wh[HMI_NODE_COUNT];
        for (uint8_t i = 0; i < HMI_NODE_COUNT; ++i) {
            wh[i] = (uint32_t)strtoul(f[3 + i], NULL, 10);
        }
        ESP_LOGD(TAG, "GW KWH[%u] %lu: %lu/%lu/%lu/%lu Wh",
                 (unsigned)idx, (unsigned long)ymd,
                 (unsigned long)wh[0], (unsigned long)wh[1],
                 (unsigned long)wh[2], (unsigned long)wh[3]);
        hmi_model_apply_kwh(idx, ymd, wh, t_ms);
        return true;
    }

    /* LIM,<id>,<per>,<v>,<ax10>,<w>,<t>,<h>,<en_mask>,<bz_n>,<bz_g> */
    if (strcmp(f[0], "LIM") == 0 && n >= 11) {
        const uint8_t id = (uint8_t)strtoul(f[1], NULL, 10);
        hmi_node_limits_t lim;
        hmi_limits_defaults(&lim);
        lim.period_s = (uint16_t)strtoul(f[2], NULL, 10);
        lim.volt_max = (uint16_t)strtoul(f[3], NULL, 10);
        lim.amp_max_x10 = (uint16_t)strtoul(f[4], NULL, 10);
        lim.watt_max = (uint16_t)strtoul(f[5], NULL, 10);
        lim.temp_max = (uint16_t)strtoul(f[6], NULL, 10);
        lim.hum_max = (uint16_t)strtoul(f[7], NULL, 10);
        lim.en_mask = (uint8_t)strtoul(f[8], NULL, 0);
        lim.buzzer_node = (uint8_t)strtoul(f[9], NULL, 10);
        lim.buzzer_gw = (uint8_t)strtoul(f[10], NULL, 10);
        if (id == 1U) {
            ESP_LOGI(TAG, "GW LIM N1: per=%us V=%u A=%.1f W=%u T=%u H=%u mask=0x%02X bzN=%u bzGW=%u",
                     (unsigned)lim.period_s, (unsigned)lim.volt_max, lim.amp_max_x10 / 10.0f,
                     (unsigned)lim.watt_max, (unsigned)lim.temp_max, (unsigned)lim.hum_max,
                     (unsigned)lim.en_mask, (unsigned)lim.buzzer_node, (unsigned)lim.buzzer_gw);
        }
        hmi_model_apply_lim(id, &lim, t_ms);
        return true;
    }

    /* RLY,<id>,<mode>,<actual_on>,<tripped>,<auto_cut>,<on_min>,<off_min> */
    if (strcmp(f[0], "RLY") == 0 && n >= 8) {
        const uint8_t id = (uint8_t)strtoul(f[1], NULL, 10);
        const hmi_relay_mode_t mode = (hmi_relay_mode_t)strtoul(f[2], NULL, 10);
        const bool act_on   = strtoul(f[3], NULL, 10) != 0UL;
        const bool tripped  = strtoul(f[4], NULL, 10) != 0UL;
        const bool auto_cut = strtoul(f[5], NULL, 10) != 0UL;
        const uint16_t on_m  = (uint16_t)strtoul(f[6], NULL, 10);
        const uint16_t off_m = (uint16_t)strtoul(f[7], NULL, 10);
        ESP_LOGI(TAG, "GW RLY N%u: mode=%u on=%u trip=%u cut=%u %02u:%02u->%02u:%02u",
                 (unsigned)id, (unsigned)mode, act_on ? 1U : 0U, tripped ? 1U : 0U,
                 auto_cut ? 1U : 0U,
                 (unsigned)(on_m / 60U), (unsigned)(on_m % 60U),
                 (unsigned)(off_m / 60U), (unsigned)(off_m % 60U));
        hmi_model_apply_relay(id, mode, act_on, tripped, auto_cut, on_m, off_m, t_ms);
        return true;
    }

    /* NET,<mode>,<act>,<w_ok>,<w_rssi>,<g4_ok>,<g4_csq>,<mq_ok>,<gw_bz>,<ssid>,<ip>,<op>[,<mq_en>] */
    if (strcmp(f[0], "NET") == 0 && n >= 12) {
        const hmi_net_mode_t mode = (hmi_net_mode_t)strtoul(f[1], NULL, 10);
        const hmi_net_active_t act = (hmi_net_active_t)strtoul(f[2], NULL, 10);
        const bool w_ok = strtoul(f[3], NULL, 10) != 0UL;
        const int16_t w_rssi = (int16_t)strtol(f[4], NULL, 10);
        const bool g4_ok = strtoul(f[5], NULL, 10) != 0UL;
        const uint8_t g4_csq = (uint8_t)strtoul(f[6], NULL, 10);
        const bool mq_ok = strtoul(f[7], NULL, 10) != 0UL;
        const bool gw_bz = strtoul(f[8], NULL, 10) != 0UL;
        const bool has_mq_en = (n >= 13);
        const bool mq_en = has_mq_en ? (strtoul(f[12], NULL, 10) != 0UL) : true;
        static char s_prev_net_log[96] = "";
        char cur_net_log[96];
        snprintf(cur_net_log, sizeof(cur_net_log),
                 "mode=%u act=%u wifi=%u(%d) g4=%u(csq=%u op=%s) mq=%u ip=%s",
                 (unsigned)mode, (unsigned)act, w_ok ? 1U : 0U, (int)w_rssi,
                 g4_ok ? 1U : 0U, (unsigned)g4_csq, f[11], mq_ok ? 1U : 0U, f[10]);
        if (strcmp(s_prev_net_log, cur_net_log) != 0) {
            strlcpy(s_prev_net_log, cur_net_log, sizeof(s_prev_net_log));
            ESP_LOGI(TAG, "GW NET: %s", cur_net_log);
        }
        hmi_model_apply_net(mode, act, w_ok, w_rssi, g4_ok, g4_csq,
                            mq_ok, gw_bz, f[9], f[10], f[11],
                            has_mq_en, mq_en, t_ms);
        return true;
    }

    /* ACK,<cmd>,<id>,<err> */
    if (strcmp(f[0], "ACK") == 0 && n >= 4) {
        const uint8_t id = (uint8_t)strtoul(f[2], NULL, 10);
        const uint8_t err = (uint8_t)strtoul(f[3], NULL, 10);
        hmi_model_apply_ack(f[1], id, err, t_ms);
        return true;
    }

    /* AP,<idx>,<total>,<rssi>,<ssid> */
    if (strcmp(f[0], "AP") == 0 && n >= 5) {
        const uint8_t idx = (uint8_t)strtoul(f[1], NULL, 10);
        const uint8_t total = (uint8_t)strtoul(f[2], NULL, 10);
        const int16_t rssi = (int16_t)strtol(f[3], NULL, 10);
        hmi_model_apply_ap(idx, total, rssi, f[4], t_ms);
        return true;
    }

    /* TIME,<unix_epoch_sec> */
    if (strcmp(f[0], "TIME") == 0 && n >= 2) {
        const int64_t epoch = (int64_t)strtoll(f[1], NULL, 10);
        hmi_model_apply_time(epoch, t_ms);
        return true;
    }

    /* OFF,<node_id> - Gateway chu dong bao Node mat ket noi LoRa */
    if (strcmp(f[0], "OFF") == 0 && n >= 2) {
        const uint8_t id = (uint8_t)strtoul(f[1], NULL, 10);
        ESP_LOGW(TAG, "GW OFF: node=%u OFFLINE (LoRa lost)", (unsigned)id);
        hmi_model_apply_node_offline(id, t_ms);
        return true;
    }

    /* GWENV,<temp_x10>,<hum_pct>,<status> - DHT11 tu Gateway (GPIO48) */
    if (strcmp(f[0], "GWENV") == 0 && n >= 4) {
        const int16_t t_x10 = (int16_t)strtol(f[1], NULL, 10);
        const uint16_t h_pct = (uint16_t)strtoul(f[2], NULL, 10);
        const uint8_t st = (uint8_t)strtoul(f[3], NULL, 0);
        ESP_LOGD(TAG, "GW ENV: T=%.1f H=%u%% st=0x%02X", (double)t_x10 / 10.0, (unsigned)h_pct, (unsigned)st);
        hmi_model_apply_gw_env(t_x10, h_pct, st, t_ms);
        return true;
    }

    /* GWLIM,<period_s>,<temp_max>,<hum_max>,<en_mask> */
    if (strcmp(f[0], "GWLIM") == 0 && n >= 5) {
        hmi_gw_limits_t lim;
        hmi_gw_limits_defaults(&lim);
        lim.period_s = (uint16_t)strtoul(f[1], NULL, 10);
        lim.temp_max = (uint16_t)strtoul(f[2], NULL, 10);
        lim.hum_max  = (uint16_t)strtoul(f[3], NULL, 10);
        lim.en_mask  = (uint8_t)strtoul(f[4], NULL, 0);
        hmi_gw_limits_clamp(&lim);
        hmi_model_set_gw_limits(&lim);
        ESP_LOGI(TAG, "GW LIM: per=%us T=%u H=%u mask=0x%02X",
                 (unsigned)lim.period_s, (unsigned)lim.temp_max,
                 (unsigned)lim.hum_max, (unsigned)lim.en_mask);
        return true;
    }

    /* ALMCLEAR,<src> - Dong bo 2 chieu xoa lich su canh bao tu Web/Gateway */
    if (strcmp(f[0], "ALMCLEAR") == 0 && n >= 2) {
        const uint8_t src = (uint8_t)strtoul(f[1], NULL, 10);
        ESP_LOGI(TAG, "GW ALMCLEAR: src=%u (synced from Web)", (unsigned)src);
        hmi_model_clear_alarm_log_source(src);
        return true;
    }

    /* DBG,<message> - Log chan doan truc tiep tu Gateway ESP32-S3 */
    if (strcmp(f[0], "DBG") == 0 && n >= 2) {
        ESP_LOGI(TAG, "GW DBG: %s", f[1]);
        return true;
    }

    return false;
}

static void hmi_uart_task(void *arg)
{
    (void)arg;
    uint8_t rx_chunk[64];
    char line[LINE_BUF_SIZE];
    size_t line_pos = 0U;

    uint32_t last_tick_ms = now_ms();
    uint32_t last_sync_ms = 0U;
    uint8_t boot_sync_tries = 0U;

    /* Gui SYNC ngay khi khoi dong */
    (void)hmi_proto_send_sync();
    last_sync_ms = now_ms();
    boot_sync_tries = 1U;

    for (;;) {
        const int rd = uart_read_bytes(HMI_UART_NUM, rx_chunk, sizeof(rx_chunk), pdMS_TO_TICKS(50));
        const uint32_t t = now_ms();

        if (rd > 0) {
            for (int i = 0; i < rd; ++i) {
                const char c = (char)rx_chunk[i];
                if (c == '\n') {
                    line[line_pos] = '\0';
                    if (line_pos > 0U) {
                        if (!hmi_proto_process_line(line, t)) {
                            ESP_LOGD(TAG, "Ignored line: %s", line);
                        }
                    }
                    line_pos = 0U;
                } else if (c != '\r') {
                    if (line_pos + 1U < sizeof(line)) {
                        line[line_pos++] = c;
                    } else {
                        /* Tran dong -> huy cho dong ke tiep */
                        line_pos = 0U;
                    }
                }
            }
        }

        /* Lien tuc gui SYNC (2s trong 5 lan dau, sau do 3s/lan) khi chua noi Gateway
         * de tu phuc hoi ngay khi Gateway khoi dong sau hoac cam lai day UART2 */
        if (!hmi_model_is_gw_connected()) {
            const uint32_t retry_ms = (boot_sync_tries < 5U) ? 2000U : 3000U;
            if ((uint32_t)(t - last_sync_ms) >= retry_ms) {
                (void)hmi_proto_send_sync();
                last_sync_ms = t;
                if (boot_sync_tries < 255U) boot_sync_tries++;
            }
        } else {
            boot_sync_tries = 0U;
            /* Neu da noi Gateway nhung chua co gio -> tu dong xin lai SYNC moi 3s */
            struct tm tm_chk;
            if (!hmi_model_get_local_time(&tm_chk) &&
                (uint32_t)(t - last_sync_ms) >= 3000U) {
                ESP_LOGI(TAG, "Time not synced yet -> requesting SYNC");
                (void)hmi_proto_send_sync();
                last_sync_ms = t;
            }
        }

        /* Watchdog & DEMO tick moi 250ms */
        if ((uint32_t)(t - last_tick_ms) >= 250U) {
            last_tick_ms = t;
            if (hmi_model_tick(t)) {
                ESP_LOGI(TAG, "Gateway link recovered -> SYNC");
                (void)hmi_proto_send_sync();
            }
        }
    }
}

esp_err_t hmi_proto_start(void)
{
    if (s_tx_mutex == NULL) {
        s_tx_mutex = xSemaphoreCreateMutex();
        ESP_RETURN_ON_FALSE(s_tx_mutex != NULL, ESP_ERR_NO_MEM, TAG, "TX mutex failed");
    }

    const uart_config_t cfg = {
        .baud_rate = HMI_UART_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_RETURN_ON_ERROR(uart_driver_install(HMI_UART_NUM, HMI_UART_RX_BUF_SIZE,
                                            HMI_UART_TX_BUF_SIZE, 0, NULL, 0),
                        TAG, "UART2 install failed");
    ESP_RETURN_ON_ERROR(uart_param_config(HMI_UART_NUM, &cfg), TAG, "UART2 param config failed");
    ESP_RETURN_ON_ERROR(uart_set_pin(HMI_UART_NUM, HMI_UART_TX_PIN, HMI_UART_RX_PIN,
                                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE),
                        TAG, "UART2 set pin failed");
    s_uart_ready = true;

    const BaseType_t ok = xTaskCreatePinnedToCore(
        hmi_uart_task, "hmi_uart2", 4096U, NULL, UART_TASK_PRIO, NULL, UART_TASK_CORE);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "UART2 task create failed");

    ESP_LOGI(TAG, "UART2 ready: RX=IO%d TX=IO%d %d 8N1 (Core %d)",
             HMI_UART_RX_PIN, HMI_UART_TX_PIN, HMI_UART_BAUD_RATE, UART_TASK_CORE);
    return ESP_OK;
}
