#include "gw_hmi_uart.h"
#include "board_config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "gw_hmi_uart";

#define HMI_LINE_BUF_SIZE  256U
#define HMI_MAX_CSV_FIELDS 16U

static SemaphoreHandle_t s_tx_mutex = NULL;
static bool s_ready = false;
static gw_hmi_callbacks_t s_cb = {0};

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
        return true; /* Cho phep khong checksum de de debug tay */
    }
    if (!isxdigit((unsigned char)star[1]) || !isxdigit((unsigned char)star[2]) ||
        star[3] != '\0') {
        return false;
    }
    const unsigned long expected = strtoul(star + 1, NULL, 16);
    const uint8_t actual = xor_checksum(buf, (size_t)(star - buf));
    if ((uint8_t)expected != actual) {
        ESP_LOGW(TAG, "HMI UART2 checksum mismatch: got 0x%02X exp 0x%02X",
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
        if (comma == NULL) break;
        *comma = '\0';
        p = comma + 1;
    }
    return count;
}

static void sanitize_csv(char *dst, size_t dst_sz, const char *src, const char *fallback)
{
    if (dst_sz == 0U) return;
    size_t j = 0U;
    if (src != NULL) {
        for (size_t i = 0; src[i] != '\0' && j + 1U < dst_sz; ++i) {
            char c = src[i];
            if (c == ',' || c == '*' || c == '\r' || c == '\n') continue;
            dst[j++] = c;
        }
    }
    dst[j] = '\0';
    if (j == 0U && fallback != NULL) {
        strlcpy(dst, fallback, dst_sz);
    }
}

static esp_err_t send_line(const char *payload)
{
    if (!s_ready || payload == NULL || s_tx_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    char frame[HMI_LINE_BUF_SIZE];
    const size_t plen = strlen(payload);
    const uint8_t cs = xor_checksum(payload, plen);
    const int n = snprintf(frame, sizeof(frame), "%s*%02X\r\n", payload, (unsigned)cs);
    if (n < 0 || (size_t)n >= sizeof(frame)) {
        return ESP_ERR_INVALID_SIZE;
    }
    if (xSemaphoreTake(s_tx_mutex, pdMS_TO_TICKS(100)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    const int written = uart_write_bytes(GATEWAY_HMI_UART_NUM, frame, (size_t)n);
    (void)xSemaphoreGive(s_tx_mutex);
    if (written != n) {
        ESP_LOGW(TAG, "UART2 short write %d/%d", written, n);
        return ESP_FAIL;
    }
    ESP_LOGD(TAG, "TX HMI: %s", payload);
    return ESP_OK;
}

esp_err_t gw_hmi_send_tlm(const gw_telemetry_t *tlm, int rssi, float snr)
{
    if (tlm == NULL || !gw_node_id_valid(tlm->node_id)) return ESP_ERR_INVALID_ARG;
    const uint8_t hmi_st = gw_map_hmi_sensor_status(tlm->status);
    char buf[160];
    snprintf(buf, sizeof(buf), "TLM,%u,%u,%u,%lu,%lu,%lu,%d,%u,0x%02X,%d,%.1f",
             (unsigned)tlm->node_id, (unsigned)tlm->seq,
             (unsigned)tlm->voltage_v,
             (unsigned long)tlm->current_ma,
             (unsigned long)tlm->power_mw,
             (unsigned long)tlm->energy_wh,
             (int)tlm->temperature_c,
             (unsigned)tlm->humidity_percent,
             (unsigned)hmi_st,
             rssi, (double)snr);
    return send_line(buf);
}

esp_err_t gw_hmi_send_lim(uint8_t node_id, const gw_limits_t *lim)
{
    if (!gw_node_id_valid(node_id) || lim == NULL) return ESP_ERR_INVALID_ARG;
    char buf[128];
    snprintf(buf, sizeof(buf), "LIM,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u",
             (unsigned)node_id, (unsigned)lim->period_s, (unsigned)lim->volt_max,
             (unsigned)lim->amp_max_x10, (unsigned)lim->watt_max,
             (unsigned)lim->temp_max, (unsigned)lim->hum_max,
             (unsigned)lim->en_mask, (unsigned)lim->buzzer_node,
             (unsigned)lim->buzzer);
    return send_line(buf);
}

esp_err_t gw_hmi_send_relay(uint8_t node_id, const gw_relay_cfg_t *cfg,
                            bool actual_on, bool tripped)
{
    if (!gw_node_id_valid(node_id) || cfg == NULL) return ESP_ERR_INVALID_ARG;
    char buf[96];
    snprintf(buf, sizeof(buf), "RLY,%u,%u,%u,%u,%u,%u,%u",
             (unsigned)node_id, (unsigned)cfg->mode,
             actual_on ? 1U : 0U, tripped ? 1U : 0U,
             cfg->auto_cut ? 1U : 0U,
             (unsigned)cfg->on_min, (unsigned)cfg->off_min);
    return send_line(buf);
}

esp_err_t gw_hmi_send_net(const gw_net_status_t *net)
{
    if (net == NULL) return ESP_ERR_INVALID_ARG;
    char ssid[33];
    char ip[24];
    char op[24];
    sanitize_csv(ssid, sizeof(ssid), net->ssid, "--");
    sanitize_csv(ip, sizeof(ip), net->ip, "0.0.0.0");
    sanitize_csv(op, sizeof(op), net->operator_name, "--");

    char buf[192];
    snprintf(buf, sizeof(buf), "NET,%u,%u,%u,%d,%u,%u,%u,%u,%s,%s,%s,%u",
             (unsigned)net->mode, (unsigned)net->active,
             net->wifi_ok ? 1U : 0U, (int)net->wifi_rssi,
             net->g4_ok ? 1U : 0U, (unsigned)net->g4_csq,
             net->mqtt_ok ? 1U : 0U, net->gw_buzzer_en ? 1U : 0U,
             ssid, ip, op, net->mqtt_en ? 1U : 0U);
    return send_line(buf);
}

esp_err_t gw_hmi_send_ap(uint8_t idx, uint8_t total, int16_t rssi, const char *ssid)
{
    char clean[33];
    sanitize_csv(clean, sizeof(clean), ssid, "--");
    char buf[96];
    snprintf(buf, sizeof(buf), "AP,%u,%u,%d,%s",
             (unsigned)idx, (unsigned)total, (int)rssi, clean);
    return send_line(buf);
}

esp_err_t gw_hmi_send_time(int64_t epoch_sec)
{
    if (epoch_sec < 1700000000LL) return ESP_ERR_INVALID_ARG;
    char buf[48];
    snprintf(buf, sizeof(buf), "TIME,%lld", (long long)epoch_sec);
    return send_line(buf);
}

esp_err_t gw_hmi_send_kwh(uint8_t idx, uint32_t ymd, const uint32_t wh[GW_NODE_COUNT])
{
    if (wh == NULL || idx >= 7U) return ESP_ERR_INVALID_ARG;
    char buf[96];
    snprintf(buf, sizeof(buf), "KWH,%u,%lu,%lu,%lu,%lu,%lu",
             (unsigned)idx, (unsigned long)ymd,
             (unsigned long)wh[0], (unsigned long)wh[1],
             (unsigned long)wh[2], (unsigned long)wh[3]);
    return send_line(buf);
}

esp_err_t gw_hmi_send_off(uint8_t node_id)
{
    if (!gw_node_id_valid(node_id)) return ESP_ERR_INVALID_ARG;
    char buf[24];
    snprintf(buf, sizeof(buf), "OFF,%u", (unsigned)node_id);
    return send_line(buf);
}

esp_err_t gw_hmi_send_alarm_clear(uint8_t src)
{
    char buf[24];
    snprintf(buf, sizeof(buf), "ALMCLEAR,%u", (unsigned)src);
    return send_line(buf);
}

esp_err_t gw_hmi_send_dbg(const char *msg)
{
    if (msg == NULL || msg[0] == '\0') return ESP_ERR_INVALID_ARG;
    char clean[120];
    sanitize_csv(clean, sizeof(clean), msg, "--");
    char buf[140];
    snprintf(buf, sizeof(buf), "DBG,%s", clean);
    return send_line(buf);
}

esp_err_t gw_hmi_send_ack(const char *cmd, uint8_t id, uint8_t err)
{
    if (cmd == NULL) return ESP_ERR_INVALID_ARG;
    char buf[64];
    snprintf(buf, sizeof(buf), "ACK,%s,%u,%u", cmd, (unsigned)id, (unsigned)err);
    return send_line(buf);
}

esp_err_t gw_hmi_send_gw_env(int16_t temp_x10, uint16_t hum_pct, uint8_t status)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "GWENV,%d,%u,%u",
             (int)temp_x10, (unsigned)hum_pct, (unsigned)status);
    return send_line(buf);
}

esp_err_t gw_hmi_send_gw_lim(const gw_env_limits_t *lim)
{
    if (lim == NULL) return ESP_ERR_INVALID_ARG;
    char buf[64];
    snprintf(buf, sizeof(buf), "GWLIM,%u,%u,%u,0x%02X",
             (unsigned)lim->period_s, (unsigned)lim->temp_max,
             (unsigned)lim->hum_max, (unsigned)lim->en_mask);
    return send_line(buf);
}

static void process_rx_line(char *line)
{
    size_t len = strlen(line);
    while (len > 0U && (line[len - 1U] == '\r' || line[len - 1U] == '\n' || line[len - 1U] == ' ')) {
        line[--len] = '\0';
    }
    if (len == 0U) return;
    if (!strip_and_verify_checksum(line)) return;

    char *f[HMI_MAX_CSV_FIELDS];
    const int n = split_csv(line, f, (int)HMI_MAX_CSV_FIELDS);
    if (n < 1) return;

    if (strcmp(f[0], "SYNC") == 0) {
        ESP_LOGI(TAG, "HMI RX: SYNC");
        if (s_cb.on_sync != NULL) s_cb.on_sync();
        return;
    }

    /* SET,<id>,<per>,<v>,<ax10>,<w>,<t>,<h>,<en_mask>,<bz_n>,<bz_g> */
    if (strcmp(f[0], "SET") == 0 && n >= 11) {
        const uint8_t id = (uint8_t)strtoul(f[1], NULL, 10);
        if (!gw_node_id_valid(id)) {
            (void)gw_hmi_send_ack("SET", id, 1U);
            return;
        }
        gw_limits_t lim;
        gw_limits_defaults(&lim);
        lim.period_s    = (uint16_t)strtoul(f[2], NULL, 10);
        lim.volt_max    = (uint16_t)strtoul(f[3], NULL, 10);
        lim.amp_max_x10 = (uint16_t)strtoul(f[4], NULL, 10);
        lim.watt_max    = (uint16_t)strtoul(f[5], NULL, 10);
        lim.temp_max    = (uint16_t)strtoul(f[6], NULL, 10);
        lim.hum_max     = (uint16_t)strtoul(f[7], NULL, 10);
        lim.en_mask     = (uint8_t)strtoul(f[8], NULL, 0);
        lim.buzzer_node = (uint8_t)(strtoul(f[9], NULL, 10) ? 1U : 0U);
        lim.buzzer      = (uint8_t)(strtoul(f[10], NULL, 10) ? 1U : 0U);
        gw_limits_clamp(&lim);
        if (s_cb.on_set_limits != NULL) s_cb.on_set_limits(id, &lim);
        return;
    }

    /* RLYSET,<id>,<mode>,<auto_cut>,<on_min>,<off_min> */
    if (strcmp(f[0], "RLYSET") == 0 && n >= 6) {
        const uint8_t id = (uint8_t)strtoul(f[1], NULL, 10);
        if (!gw_node_id_valid(id)) {
            (void)gw_hmi_send_ack("RLYSET", id, 1U);
            return;
        }
        gw_relay_cfg_t rc;
        gw_relay_defaults(id, &rc);
        rc.mode     = (uint8_t)strtoul(f[2], NULL, 10);
        rc.auto_cut = (uint8_t)(strtoul(f[3], NULL, 10) ? 1U : 0U);
        rc.on_min   = (uint16_t)strtoul(f[4], NULL, 10);
        rc.off_min  = (uint16_t)strtoul(f[5], NULL, 10);
        gw_relay_clamp(&rc);
        if (s_cb.on_set_relay != NULL) s_cb.on_set_relay(id, &rc);
        return;
    }

    /* NETSET,<mode>,<mqtt_en>,<gw_bz>,<action> */
    if (strcmp(f[0], "NETSET") == 0 && n >= 5) {
        unsigned mode_u = (unsigned)strtoul(f[1], NULL, 10);
        if (mode_u > GW_NET_MODE_AUTO) mode_u = GW_NET_MODE_AUTO;
        const bool mqtt_en = strtoul(f[2], NULL, 10) != 0UL;
        const bool gw_bz   = strtoul(f[3], NULL, 10) != 0UL;
        unsigned act_u     = (unsigned)strtoul(f[4], NULL, 10);
        if (act_u > GW_HMI_NET_ACTION_MUTE_BUZZER) act_u = GW_HMI_NET_ACTION_APPLY;
        if (s_cb.on_set_net != NULL) {
            s_cb.on_set_net((gw_net_mode_t)mode_u, mqtt_en, gw_bz,
                            (gw_hmi_net_action_t)act_u);
        }
        return;
    }

    /* WIFISET,<ssid>,<pass> */
    if (strcmp(f[0], "WIFISET") == 0 && n >= 2) {
        const char *ssid = f[1];
        const char *pass = (n >= 3) ? f[2] : "";
        if (ssid[0] == '\0') {
            (void)gw_hmi_send_ack("WIFISET", 0U, 1U);
            return;
        }
        if (s_cb.on_set_wifi != NULL) s_cb.on_set_wifi(ssid, pass);
        return;
    }

    /* WIFISCAN */
    if (strcmp(f[0], "WIFISCAN") == 0) {
        if (s_cb.on_wifi_scan != NULL) s_cb.on_wifi_scan();
        return;
    }

    /* GWSET,<period_s>,<temp_max>,<hum_max>,<en_mask> */
    if (strcmp(f[0], "GWSET") == 0 && n >= 5) {
        gw_env_limits_t lim;
        gw_env_limits_defaults(&lim);
        lim.period_s = (uint16_t)strtoul(f[1], NULL, 10);
        lim.temp_max = (uint16_t)strtoul(f[2], NULL, 10);
        lim.hum_max  = (uint16_t)strtoul(f[3], NULL, 10);
        lim.en_mask  = (uint8_t)strtoul(f[4], NULL, 0);
        gw_env_limits_clamp(&lim);
        if (s_cb.on_set_gw_env != NULL) s_cb.on_set_gw_env(&lim);
        return;
    }

    /* ALMCLEAR[,<src>] - Dong bo 2 chieu xoa lich su canh bao (0=tat ca, 1..4=Node) */
    if (strcmp(f[0], "ALMCLEAR") == 0) {
        const uint8_t src = (n >= 2) ? (uint8_t)strtoul(f[1], NULL, 10) : 0U;
        if (s_cb.on_alarm_clear != NULL) s_cb.on_alarm_clear(src);
        return;
    }

    ESP_LOGD(TAG, "Ignored HMI line: %s", f[0]);
}

static void gw_hmi_rx_task(void *arg)
{
    (void)arg;
    uint8_t chunk[64];
    char line[HMI_LINE_BUF_SIZE];
    size_t pos = 0U;
    (void)esp_task_wdt_add(NULL);

    for (;;) {
        (void)esp_task_wdt_reset();
        const int rd = uart_read_bytes(GATEWAY_HMI_UART_NUM, chunk, sizeof(chunk),
                                       pdMS_TO_TICKS(50));
        if (rd <= 0) continue;
        for (int i = 0; i < rd; ++i) {
            const char c = (char)chunk[i];
            if (c == '\n') {
                line[pos] = '\0';
                if (pos > 0U) process_rx_line(line);
                pos = 0U;
            } else if (c != '\r') {
                if (pos + 1U < sizeof(line)) {
                    line[pos++] = c;
                } else {
                    pos = 0U;
                }
            }
        }
    }
}

esp_err_t gw_hmi_uart_start(const gw_hmi_callbacks_t *callbacks)
{
    if (callbacks != NULL) {
        s_cb = *callbacks;
    }
    if (s_tx_mutex == NULL) {
        s_tx_mutex = xSemaphoreCreateMutex();
        ESP_RETURN_ON_FALSE(s_tx_mutex != NULL, ESP_ERR_NO_MEM, TAG, "TX mutex alloc failed");
    }

    const uart_config_t cfg = {
        .baud_rate = GATEWAY_HMI_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_RETURN_ON_ERROR(uart_driver_install(GATEWAY_HMI_UART_NUM, 1024, 1024, 0, NULL, 0),
                        TAG, "UART2 driver install failed");
    ESP_RETURN_ON_ERROR(uart_param_config(GATEWAY_HMI_UART_NUM, &cfg),
                        TAG, "UART2 param config failed");
    ESP_RETURN_ON_ERROR(uart_set_pin(GATEWAY_HMI_UART_NUM, GATEWAY_UART2_TX_PIN,
                                     GATEWAY_UART2_RX_PIN,
                                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE),
                        TAG, "UART2 set pin failed");
    (void)gpio_set_pull_mode((gpio_num_t)GATEWAY_UART2_RX_PIN, GPIO_PULLUP_ONLY);
    s_ready = true;

    const BaseType_t ok = xTaskCreatePinnedToCore(
        gw_hmi_rx_task, "gw_hmi_uart2", 4096U, NULL, 4U, NULL, 0);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "UART2 task create failed");

    ESP_LOGI(TAG, "UART2 HMI bridge ready: TX=IO%d RX=IO%d %u 8N1",
             GATEWAY_UART2_TX_PIN, GATEWAY_UART2_RX_PIN, (unsigned)GATEWAY_HMI_BAUD_RATE);
    return ESP_OK;
}
