#include "gw_modem_a7670.h"
#include "board_config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "gw_a7670c";

#define MODEM_BAUD_RATE      115200
#define MODEM_RX_BUF_SIZE    2048
#define MODEM_TX_BUF_SIZE    1024
#define MODEM_LINE_MAX       512

#define PROBE_INTERVAL_MS    3000U
#define POLL_INTERVAL_MS     15000U
#define REG_RETRY_MS         2500U
#define READY_MAX_FAILS      3U

typedef enum {
    MODEM_ST_PROBE = 0,
    MODEM_ST_SIM_CHECK,
    MODEM_ST_NET_REG,
    MODEM_ST_READY,
} modem_fsm_t;

typedef enum {
    URC_RX_IDLE = 0,
    URC_RX_TOPIC,
    URC_RX_PAYLOAD,
} urc_rx_mode_t;

static bool s_inited = false;
static gw_modem_callbacks_t s_cb = {0};
static gw_modem_status_t s_st = {0};
static modem_fsm_t s_fsm = MODEM_ST_PROBE;
static uint32_t s_next_action_ms = 0U;
static bool s_reset_req = false;
static bool s_first_status_sent = false;
static uint8_t s_apn_idx = 0U;
static uint8_t s_probe_cfg_idx = 0U;
static uint32_t s_rx_bytes_total = 0U;
static bool s_time_reported = false;
static uint8_t s_ready_fail_cnt = 0U;
static uint8_t s_pub_fail_cnt = 0U;
static bool s_skip_prompt_space = false;

static void emit_dbg(const char *msg)
{
    if (s_cb.on_debug != NULL && msg != NULL && msg[0] != '\0') {
        s_cb.on_debug(msg);
    }
}

/* Bo dem dong & phan tich URC +CMQTTRX* */
static char s_line_buf[MODEM_LINE_MAX];
static size_t s_line_pos = 0U;
static urc_rx_mode_t s_urc_mode = URC_RX_IDLE;
static size_t s_urc_expect = 0U;
static char s_urc_topic[128];
static size_t s_urc_topic_len = 0U;
static char s_urc_payload[448];
static size_t s_urc_payload_len = 0U;

/* Luu dong tra loi tu lenh AT dang cho */
static char s_wait_match[64];
static char s_wait_line[256];
static bool s_wait_matched = false;
static bool s_saw_ok = false;
static bool s_saw_error = false;
static bool s_saw_prompt = false;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void notify_status(void)
{
    if (s_cb.on_status_changed != NULL) {
        s_cb.on_status_changed(&s_st);
    }
}

static void set_operator_clean(const char *raw)
{
    if (raw == NULL || raw[0] == '\0') return;
    char tmp[24];
    size_t j = 0U;
    for (size_t i = 0; raw[i] != '\0' && j + 1U < sizeof(tmp); ++i) {
        char c = raw[i];
        if (c == '"' || c == ',' || c == '*' || c == '\r' || c == '\n') continue;
        tmp[j++] = c;
    }
    tmp[j] = '\0';
    if (strcmp(tmp, "45202") == 0) strlcpy(tmp, "Wintel/VNPT", sizeof(tmp));
    else if (strcmp(tmp, "45204") == 0) strlcpy(tmp, "Viettel", sizeof(tmp));
    else if (strcmp(tmp, "45201") == 0) strlcpy(tmp, "MobiFone", sizeof(tmp));
    else if (strcmp(tmp, "45205") == 0) strlcpy(tmp, "Vietnamobile", sizeof(tmp));
    else if (strcmp(tmp, "45209") == 0) strlcpy(tmp, "Wintel", sizeof(tmp));
    if (j > 0U && strcmp(s_st.operator_name, tmp) != 0) {
        strlcpy(s_st.operator_name, tmp, sizeof(s_st.operator_name));
    }
}

/* Parse +CCLK: "26/11/26,23:10:05+28" -> Unix epoch (UTC) */
static bool parse_cclk_to_epoch(const char *line, int64_t *out_epoch)
{
    const char *q1 = strchr(line, '"');
    if (q1 == NULL) return false;
    int yy = 0, mm = 0, dd = 0, hh = 0, mi = 0, ss = 0, tzq = 0;
    char sign = '+';
    if (sscanf(q1 + 1, "%d/%d/%d,%d:%d:%d%c%d",
               &yy, &mm, &dd, &hh, &mi, &ss, &sign, &tzq) < 6) {
        return false;
    }
    if (yy < 24 || yy > 99 || mm < 1 || mm > 12 || dd < 1 || dd > 31) {
        return false;
    }

    const int year = 2000 + yy;
    static const int mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int64_t days = 0;
    for (int y = 1970; y < year; ++y) {
        const bool leap = ((y % 4 == 0) && (y % 100 != 0)) || (y % 400 == 0);
        days += leap ? 366 : 365;
    }
    const bool cur_leap = ((year % 4 == 0) && (year % 100 != 0)) || (year % 400 == 0);
    for (int m = 1; m < mm; ++m) {
        days += mdays[m - 1];
        if (m == 2 && cur_leap) days += 1;
    }
    days += (dd - 1);

    int64_t local_sec = days * 86400LL + (int64_t)hh * 3600LL + (int64_t)mi * 60LL + (int64_t)ss;
    int64_t tz_offset_sec = (int64_t)tzq * 900LL;
    if (sign == '-') tz_offset_sec = -tz_offset_sec;
    int64_t utc_epoch = local_sec - tz_offset_sec;
    if (utc_epoch < 1700000000LL) return false;
    if (out_epoch != NULL) *out_epoch = utc_epoch;
    return true;
}

static void handle_urc_line(const char *line)
{
    if (line[0] == '\0') return;

    if (strcmp(line, "OK") == 0) {
        s_saw_ok = true;
    } else if (strcmp(line, "ERROR") == 0 || strncmp(line, "+CME ERROR:", 11) == 0 ||
               strncmp(line, "+CMS ERROR:", 11) == 0) {
        s_saw_error = true;
    }

    if (s_wait_match[0] != '\0' && strstr(line, s_wait_match) != NULL) {
        strlcpy(s_wait_line, line, sizeof(s_wait_line));
        s_wait_matched = true;
    }

    if (strcmp(line, "RDY") == 0 || strncmp(line, "*ATREADY:", 9) == 0) {
        ESP_LOGW(TAG, "A7670C URC reboot detected: %s", line);
        char d[64];
        snprintf(d, sizeof(d), "4G URC REBOOT (%.24s) - check 5V!", line);
        emit_dbg(d);
        if (s_st.mqtt_ok) {
            s_st.mqtt_ok = false;
            notify_status();
        }
        return;
    }

    if (strncmp(line, "+CMQTTCONNLOST:", 15) == 0) {
        ESP_LOGW(TAG, "4G MQTT connection lost: %s", line);
        char d[64];
        snprintf(d, sizeof(d), "4G %.56s", line);
        emit_dbg(d);
        if (s_st.mqtt_ok) {
            s_st.mqtt_ok = false;
            notify_status();
        }
        return;
    }

    if (strncmp(line, "+CMQTTRXSTART:", 14) == 0) {
        s_urc_topic[0] = '\0';
        s_urc_topic_len = 0U;
        s_urc_payload[0] = '\0';
        s_urc_payload_len = 0U;
        s_urc_mode = URC_RX_IDLE;
        return;
    }
    if (strncmp(line, "+CMQTTRXTOPIC:", 14) == 0) {
        int idx = 0, len = 0;
        if (sscanf(line + 14, " %d,%d", &idx, &len) == 2 && len > 0) {
            s_urc_expect = (size_t)len;
            s_urc_mode = URC_RX_TOPIC;
        }
        return;
    }
    if (strncmp(line, "+CMQTTRXPAYLOAD:", 16) == 0) {
        int idx = 0, len = 0;
        if (sscanf(line + 16, " %d,%d", &idx, &len) == 2 && len > 0) {
            s_urc_expect = (size_t)len;
            s_urc_mode = URC_RX_PAYLOAD;
        }
        return;
    }
    if (strncmp(line, "+CMQTTRXEND:", 12) == 0) {
        s_urc_mode = URC_RX_IDLE;
        s_urc_topic[s_urc_topic_len] = '\0';
        s_urc_payload[s_urc_payload_len] = '\0';
        if (s_urc_topic_len > 0U && s_urc_payload_len > 0U && s_cb.on_mqtt_rx != NULL) {
            ESP_LOGI(TAG, "4G MQTT RX topic=%s len=%u", s_urc_topic, (unsigned)s_urc_payload_len);
            s_cb.on_mqtt_rx(s_urc_topic, s_urc_payload);
        }
        return;
    }
}

static void feed_rx_bytes(const uint8_t *buf, int len)
{
    for (int i = 0; i < len; ++i) {
        const char c = (char)buf[i];

        if (s_urc_mode == URC_RX_TOPIC) {
            if (s_urc_topic_len + 1U < sizeof(s_urc_topic)) {
                s_urc_topic[s_urc_topic_len++] = c;
            }
            if (--s_urc_expect == 0U) {
                s_urc_topic[s_urc_topic_len] = '\0';
                s_urc_mode = URC_RX_IDLE;
            }
            continue;
        }
        if (s_urc_mode == URC_RX_PAYLOAD) {
            if (s_urc_payload_len + 1U < sizeof(s_urc_payload)) {
                s_urc_payload[s_urc_payload_len++] = c;
            }
            if (--s_urc_expect == 0U) {
                s_urc_payload[s_urc_payload_len] = '\0';
                s_urc_mode = URC_RX_IDLE;
            }
            continue;
        }

        if (c == '>' && s_line_pos == 0U) {
            s_saw_prompt = true;
            s_skip_prompt_space = true;
            continue;
        }
        if (s_skip_prompt_space) {
            s_skip_prompt_space = false;
            if (c == ' ') continue;
        }

        if (c == '\n') {
            s_line_buf[s_line_pos] = '\0';
            if (s_line_pos > 0U) {
                handle_urc_line(s_line_buf);
            }
            s_line_pos = 0U;
        } else if (c != '\r') {
            if (s_line_pos + 1U < sizeof(s_line_buf)) {
                s_line_buf[s_line_pos++] = c;
            } else {
                s_line_pos = 0U;
            }
        }
    }
}

static void pump_uart(uint32_t wait_ms)
{
    uint8_t chunk[128];
    const int rd = uart_read_bytes(SIM7670_UART_NUM, chunk, sizeof(chunk),
                                   wait_ms > 0U ? pdMS_TO_TICKS(wait_ms) : 0U);
    if (rd > 0) {
        s_rx_bytes_total += (uint32_t)rd;
        feed_rx_bytes(chunk, rd);
    }
}

/* wait_ok_after_match=true cho lenh truy van (+CSQ/+CEREG/+COPS...) de xa sach dong OK duoi,
 * wait_ok_after_match=false cho URC bat dong bo (+CMQTTCONNECT/+CMQTTSUB/+CMQTTPUB...) */
static bool send_at_wait(const char *cmd, const char *expect_substr,
                         char *matched_out, size_t matched_cap,
                         uint32_t timeout_ms, bool wait_prompt,
                         bool wait_ok_after_match)
{
    if (!s_inited) return false;
    pump_uart(0U);
    if (s_urc_mode == URC_RX_IDLE) {
        s_line_pos = 0U;
        s_skip_prompt_space = false;
    }

    s_saw_ok = false;
    s_saw_error = false;
    s_saw_prompt = false;
    s_wait_matched = false;
    s_wait_line[0] = '\0';
    strlcpy(s_wait_match, expect_substr ? expect_substr : "", sizeof(s_wait_match));

    if (cmd != NULL && cmd[0] != '\0') {
        (void)uart_write_bytes(SIM7670_UART_NUM, cmd, strlen(cmd));
        (void)uart_write_bytes(SIM7670_UART_NUM, "\r\n", 2U);
    }

    const uint32_t t0 = now_ms();
    uint32_t matched_at = 0U;
    while ((uint32_t)(now_ms() - t0) < timeout_ms) {
        pump_uart(15U);
        if (esp_task_wdt_status(NULL) == ESP_OK) {
            (void)esp_task_wdt_reset();
        }
        if (wait_prompt) {
            if (s_saw_prompt) return true;
            if (s_saw_error) return false;
            continue;
        }
        if (expect_substr != NULL && expect_substr[0] != '\0') {
            if (s_wait_matched) {
                if (matched_at == 0U) matched_at = now_ms();
                if (!wait_ok_after_match || s_saw_ok ||
                    (uint32_t)(now_ms() - matched_at) >= 120U) {
                    if (matched_out != NULL && matched_cap > 0U) {
                        strlcpy(matched_out, s_wait_line, matched_cap);
                    }
                    return true;
                }
            }
            if (s_saw_error) return false;
        } else {
            if (s_saw_ok) return true;
            if (s_saw_error) return false;
        }
    }
    if (s_wait_matched && matched_out != NULL && matched_cap > 0U) {
        strlcpy(matched_out, s_wait_line, matched_cap);
        return true;
    }
    return false;
}

static bool send_data_after_prompt(const char *cmd, const char *data, size_t data_len,
                                   uint32_t timeout_ms)
{
    if (!send_at_wait(cmd, NULL, NULL, 0U, timeout_ms, true, false)) {
        return false;
    }
    s_saw_ok = false;
    s_saw_error = false;
    s_wait_match[0] = '\0';
    (void)uart_write_bytes(SIM7670_UART_NUM, data, data_len);

    const uint32_t t0 = now_ms();
    while ((uint32_t)(now_ms() - t0) < timeout_ms) {
        pump_uart(15U);
        if (esp_task_wdt_status(NULL) == ESP_OK) {
            (void)esp_task_wdt_reset();
        }
        if (s_saw_ok) return true;
        if (s_saw_error) return false;
    }
    return false;
}

static bool query_signal_and_operator(char *real_op_out, size_t op_cap)
{
    char line[160];
    bool has_op = false;
    if (real_op_out != NULL && op_cap > 0U) real_op_out[0] = '\0';

    if (send_at_wait("AT+CSQ", "+CSQ:", line, sizeof(line), 1000U, false, true)) {
        int rssi = 99, ber = 99;
        if (sscanf(line, "+CSQ: %d,%d", &rssi, &ber) >= 1) {
            s_st.csq = (rssi >= 0 && rssi <= 31) ? (uint8_t)rssi : 0U;
        }
    }
    if (send_at_wait("AT+COPS?", "+COPS:", line, sizeof(line), 1000U, false, true)) {
        const char *q1 = strchr(line, '"');
        if (q1 != NULL) {
            const char *q2 = strchr(q1 + 1, '"');
            if (q2 != NULL && q2 > q1 + 1) {
                char op[32];
                size_t len = (size_t)(q2 - (q1 + 1));
                if (len >= sizeof(op)) len = sizeof(op) - 1U;
                memcpy(op, q1 + 1, len);
                op[len] = '\0';
                if (real_op_out != NULL && op_cap > 0U) {
                    strlcpy(real_op_out, op, op_cap);
                }
                has_op = true;
            }
        }
    }
    return has_op;
}

static bool extract_ip_from_cgpaddr(const char *line, char *ip_out, size_t cap)
{
    const char *comma = strchr(line, ',');
    if (comma == NULL) return false;
    const char *ip = comma + 1;
    while (*ip == ' ' || *ip == '"') ip++;
    if (!isdigit((unsigned char)*ip) || strncmp(ip, "0.0.0.0", 7) == 0) {
        return false;
    }
    char ip_clean[24];
    size_t j = 0U;
    while (ip[j] != '\0' && ip[j] != '"' && ip[j] != ',' &&
           ip[j] != ' ' && j + 1U < sizeof(ip_clean)) {
        ip_clean[j] = ip[j];
        j++;
    }
    ip_clean[j] = '\0';
    if (strchr(ip_clean, '.') == NULL) return false;
    strlcpy(ip_out, ip_clean, cap);
    return true;
}

static bool query_ip_address(void)
{
    char line[160];
    if (send_at_wait("AT+CGPADDR=1", "+CGPADDR:", line, sizeof(line), 1000U, false, true) &&
        extract_ip_from_cgpaddr(line, s_st.ip, sizeof(s_st.ip))) {
        return true;
    }
    if (send_at_wait("AT+CGPADDR", "+CGPADDR:", line, sizeof(line), 1000U, false, true) &&
        extract_ip_from_cgpaddr(line, s_st.ip, sizeof(s_st.ip))) {
        return true;
    }
    return false;
}

/* Tra ve: 0=chua dang ky song, 1=da dang ky nhung chua co IP, 2=da co song + IP */
static int query_registration_and_ip(const char *real_op, bool allow_activate)
{
    char line[160];
    bool reg_ok = false;

    /* Chap nhan ca stat=1 (home) va stat=5 (roaming: bat buoc cho SIM Wintel 055!) */
    if (send_at_wait("AT+CEREG?", "+CEREG:", line, sizeof(line), 1000U, false, true)) {
        int n = 0, stat = 0;
        if (sscanf(line, "+CEREG: %d,%d", &n, &stat) == 2 && (stat == 1 || stat == 5)) {
            reg_ok = true;
        }
    }
    if (!reg_ok && send_at_wait("AT+CGREG?", "+CGREG:", line, sizeof(line), 1000U, false, true)) {
        int n = 0, stat = 0;
        if (sscanf(line, "+CGREG: %d,%d", &n, &stat) == 2 && (stat == 1 || stat == 5)) {
            reg_ok = true;
        }
    }
    if (!reg_ok && send_at_wait("AT+CREG?", "+CREG:", line, sizeof(line), 1000U, false, true)) {
        int n = 0, stat = 0;
        if (sscanf(line, "+CREG: %d,%d", &n, &stat) == 2 && (stat == 1 || stat == 5)) {
            reg_ok = true;
        }
    }
    if (!reg_ok) return 0;

    if (query_ip_address()) return 2;
    if (!allow_activate) return 1;

    /* Chua co IP -> luan phien thu APN chuan cho Wintel / VinaPhone / Viettel / MobiFone */
    static const char *const k_apns[] = { "m3-world", "wintel", "", "v-internet", "m-wap" };
    const char *apn = k_apns[s_apn_idx % 5U];
    if (s_apn_idx == 0U && real_op != NULL) {
        if (strstr(real_op, "VIETTEL") != NULL || strstr(real_op, "Viettel") != NULL) {
            apn = "v-internet";
        } else if (strstr(real_op, "MOBI") != NULL || strstr(real_op, "Mobi") != NULL) {
            apn = "m-wap";
        }
    }
    s_apn_idx = (uint8_t)((s_apn_idx + 1U) % 5U);

    char cmd[64];
    snprintf(cmd, sizeof(cmd), "AT+CGDCONT=1,\"IP\",\"%s\"", apn);
    (void)send_at_wait(cmd, NULL, NULL, 0U, 800U, false, false);
    (void)send_at_wait("AT+CGACT=1,1", NULL, NULL, 0U, 3000U, false, false);
    ESP_LOGI(TAG, "4G tried PDP activation APN='%s'", apn);

    return query_ip_address() ? 2 : 1;
}

static void query_bts_clock(void)
{
    if (s_time_reported || s_cb.on_network_time == NULL) return;
    char line[128];
    if (send_at_wait("AT+CCLK?", "+CCLK:", line, sizeof(line), 500U, false, true)) {
        int64_t epoch = 0;
        if (parse_cclk_to_epoch(line, &epoch)) {
            s_time_reported = true;
            ESP_LOGI(TAG, "4G BTS clock synced: %s -> epoch=%lld", line, (long long)epoch);
            s_cb.on_network_time(epoch);
        }
    }
}

esp_err_t gw_modem_init(const gw_modem_callbacks_t *cb)
{
    if (cb != NULL) s_cb = *cb;

    memset(&s_st, 0, sizeof(s_st));
    strlcpy(s_st.operator_name, "No4G", sizeof(s_st.operator_name));
    strlcpy(s_st.ip, "0.0.0.0", sizeof(s_st.ip));

    gpio_reset_pin(SIM7670_DTR_PIN);
    gpio_set_direction(SIM7670_DTR_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(SIM7670_DTR_PIN, 0);

    const uart_config_t ucfg = {
        .baud_rate = MODEM_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_RETURN_ON_ERROR(uart_driver_install(SIM7670_UART_NUM, MODEM_RX_BUF_SIZE,
                                            MODEM_TX_BUF_SIZE, 0, NULL, 0),
                        TAG, "UART1 install failed");
    ESP_RETURN_ON_ERROR(uart_param_config(SIM7670_UART_NUM, &ucfg),
                        TAG, "UART1 param failed");
    ESP_RETURN_ON_ERROR(uart_set_pin(SIM7670_UART_NUM, SIM7670_UART_TX_PIN,
                                     SIM7670_UART_RX_PIN,
                                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE),
                        TAG, "UART1 set pin failed");

    s_inited = true;
    s_fsm = MODEM_ST_PROBE;
    s_next_action_ms = now_ms() + 1000U;
    ESP_LOGI(TAG, "A7670C UART1 ready: TX=IO%d RX=IO%d DTR=IO%d (115200 8N1)",
             SIM7670_UART_TX_PIN, SIM7670_UART_RX_PIN, SIM7670_DTR_PIN);
    return ESP_OK;
}

void gw_modem_request_reset(void)
{
    s_reset_req = true;
}

void gw_modem_get_status(gw_modem_status_t *out)
{
    if (out != NULL) *out = s_st;
}

bool gw_modem_mqtt_is_connected(void)
{
    return s_st.mqtt_ok;
}

void gw_modem_mqtt_disconnect(void)
{
    if (!s_inited) return;
    if (s_st.mqtt_ok) {
        (void)send_at_wait("AT+CMQTTDISC=0,30", NULL, NULL, 0U, 1500U, false, false);
        (void)send_at_wait("AT+CMQTTREL=0", NULL, NULL, 0U, 800U, false, false);
        (void)send_at_wait("AT+CMQTTSTOP", NULL, NULL, 0U, 1500U, false, false);
        s_st.mqtt_ok = false;
        notify_status();
    }
}

bool gw_modem_mqtt_connect(const char *client_id, const char *host, int port,
                           uint16_t keepalive_s, const char *sub_topic)
{
    if (!s_inited || !s_st.net_ok || client_id == NULL || host == NULL) {
        return false;
    }

    ESP_LOGI(TAG, "4G MQTT connecting tcp://%s:%d as %s...", host, port, client_id);

    (void)send_at_wait("AT+CMQTTDISC=0,30", NULL, NULL, 0U, 800U, false, false);
    (void)send_at_wait("AT+CMQTTREL=0", NULL, NULL, 0U, 600U, false, false);
    (void)send_at_wait("AT+CMQTTSTOP", NULL, NULL, 0U, 1000U, false, false);
    vTaskDelay(pdMS_TO_TICKS(100));

    char line[160];
    if (!send_at_wait("AT+CMQTTSTART", "+CMQTTSTART:", line, sizeof(line), 5000U, false, false)) {
        ESP_LOGW(TAG, "4G CMQTTSTART no +CMQTTSTART; continuing");
    }

    char cmd[192];
    snprintf(cmd, sizeof(cmd), "AT+CMQTTACCQ=0,\"%s\",0", client_id);
    if (!send_at_wait(cmd, NULL, NULL, 0U, 2000U, false, false)) {
        ESP_LOGW(TAG, "4G CMQTTACCQ failed");
        return false;
    }

    snprintf(cmd, sizeof(cmd), "AT+CMQTTCONNECT=0,\"tcp://%s:%d\",%u,1",
             host, port, (unsigned)keepalive_s);
    if (!send_at_wait(cmd, "+CMQTTCONNECT:", line, sizeof(line), 12000U, false, false) ||
        strstr(line, "0,0") == NULL) {
        ESP_LOGW(TAG, "4G CMQTTCONNECT failed: %s", line);
        strlcpy(s_st.operator_name, "MqFail", sizeof(s_st.operator_name));
        notify_status();
        (void)send_at_wait("AT+CMQTTREL=0", NULL, NULL, 0U, 800U, false, false);
        return false;
    }

    if (sub_topic != NULL && sub_topic[0] != '\0') {
        const size_t tlen = strlen(sub_topic);
        snprintf(cmd, sizeof(cmd), "AT+CMQTTSUBTOPIC=0,%u,1", (unsigned)tlen);
        bool sub_ok = false;
        if (send_data_after_prompt(cmd, sub_topic, tlen, 3000U) &&
            send_at_wait("AT+CMQTTSUB=0", "+CMQTTSUB:", line, sizeof(line), 6000U, false, false) &&
            strstr(line, "0,0") != NULL) {
            sub_ok = true;
        } else {
            /* Fallback 1-step AT+CMQTTSUB=0,<len>,1 tren mot so ban FW A7670C */
            snprintf(cmd, sizeof(cmd), "AT+CMQTTSUB=0,%u,1", (unsigned)tlen);
            if (send_data_after_prompt(cmd, sub_topic, tlen, 4000U)) {
                sub_ok = true;
            }
        }
        if (!sub_ok) {
            ESP_LOGW(TAG, "4G CMQTTSUB failed");
            gw_modem_mqtt_disconnect();
            return false;
        }
    }

    s_st.mqtt_ok = true;
    s_pub_fail_cnt = 0U;
    notify_status();
    emit_dbg("4G MQTT CONNECTED+SUB OK");
    ESP_LOGI(TAG, "4G MQTT connected & subscribed to %s", sub_topic ? sub_topic : "(none)");
    return true;
}

bool gw_modem_mqtt_subscribe(const char *sub_topic)
{
    if (!s_inited || !s_st.mqtt_ok || sub_topic == NULL || sub_topic[0] == '\0') {
        return false;
    }
    const size_t tlen = strlen(sub_topic);
    char cmd[64];
    char line[160];
    snprintf(cmd, sizeof(cmd), "AT+CMQTTSUBTOPIC=0,%u,1", (unsigned)tlen);
    if (send_data_after_prompt(cmd, sub_topic, tlen, 3000U) &&
        send_at_wait("AT+CMQTTSUB=0", "+CMQTTSUB:", line, sizeof(line), 6000U, false, false) &&
        strstr(line, "0,0") != NULL) {
        ESP_LOGI(TAG, "4G MQTT subscribed extra topic: %s", sub_topic);
        return true;
    }
    snprintf(cmd, sizeof(cmd), "AT+CMQTTSUB=0,%u,1", (unsigned)tlen);
    if (send_data_after_prompt(cmd, sub_topic, tlen, 4000U)) {
        ESP_LOGI(TAG, "4G MQTT subscribed extra topic (1-step): %s", sub_topic);
        return true;
    }
    ESP_LOGW(TAG, "4G MQTT extra subscribe failed: %s", sub_topic);
    return false;
}

bool gw_modem_mqtt_publish(const char *topic, const char *payload, bool retain)
{
    if (!s_inited || !s_st.mqtt_ok || topic == NULL || payload == NULL) {
        return false;
    }
    const size_t tlen = strlen(topic);
    const size_t plen = strlen(payload);
    char cmd[64];
    char line[128] = "";

    snprintf(cmd, sizeof(cmd), "AT+CMQTTTOPIC=0,%u", (unsigned)tlen);
    if (!send_data_after_prompt(cmd, topic, tlen, 2500U)) {
        emit_dbg("4G PUB FAIL: CMQTTTOPIC");
        if (++s_pub_fail_cnt >= 2U) {
            s_st.mqtt_ok = false;
            notify_status();
        }
        return false;
    }

    snprintf(cmd, sizeof(cmd), "AT+CMQTTPAYLOAD=0,%u", (unsigned)plen);
    if (!send_data_after_prompt(cmd, payload, plen, 2500U)) {
        emit_dbg("4G PUB FAIL: CMQTTPAYLOAD");
        if (++s_pub_fail_cnt >= 2U) {
            s_st.mqtt_ok = false;
            notify_status();
        }
        return false;
    }

    /* Mot so ban FW A7670C khong chap nhan tham so thu 4 = 0, hoac yeu cau QoS 1 */
    bool pub_ok = false;
    if (retain) {
        snprintf(cmd, sizeof(cmd), "AT+CMQTTPUB=0,0,60,1");
    } else {
        snprintf(cmd, sizeof(cmd), "AT+CMQTTPUB=0,0,60");
    }
    if (send_at_wait(cmd, "+CMQTTPUB:", line, sizeof(line), 6000U, false, false) &&
        strstr(line, "0,0") != NULL) {
        pub_ok = true;
    } else if (!retain) {
        line[0] = '\0';
        if (send_at_wait("AT+CMQTTPUB=0,1,60", "+CMQTTPUB:", line, sizeof(line), 6000U, false, false) &&
            strstr(line, "0,0") != NULL) {
            pub_ok = true;
        }
    }

    if (!pub_ok) {
        char d[96];
        snprintf(d, sizeof(d), "4G PUB FAIL: %.48s (r=%u)", line[0] ? line : "no_resp", retain ? 1U : 0U);
        emit_dbg(d);
        ESP_LOGW(TAG, "4G MQTT publish failed: %s", line);
        if (++s_pub_fail_cnt >= 2U) {
            s_st.mqtt_ok = false;
            notify_status();
        }
        return false;
    }
    s_pub_fail_cnt = 0U;
    if (!retain) {
        const char *tail = strrchr(topic, '/');
        char d[64];
        snprintf(d, sizeof(d), "4G PUB OK %.24s (%uB)", tail ? tail + 1 : topic, (unsigned)plen);
        emit_dbg(d);
    }
    return true;
}

void gw_modem_tick(bool enable_4g)
{
    if (!s_inited) return;

    pump_uart(0U);

    if (!enable_4g) {
        if (s_st.mqtt_ok) {
            gw_modem_mqtt_disconnect();
        }
        return;
    }

    const uint32_t t = now_ms();

    if (s_reset_req) {
        s_reset_req = false;
        ESP_LOGW(TAG, "Resetting A7670C via AT+CRESET...");
        gw_modem_mqtt_disconnect();
        (void)send_at_wait("AT+CRESET", NULL, NULL, 0U, 1000U, false, false);
        s_st.modem_present = false;
        s_st.sim_ready = false;
        s_st.net_ok = false;
        s_st.csq = 0U;
        strlcpy(s_st.ip, "0.0.0.0", sizeof(s_st.ip));
        strlcpy(s_st.operator_name, "Reset4G", sizeof(s_st.operator_name));
        s_apn_idx = 0U;
        s_fsm = MODEM_ST_PROBE;
        s_next_action_ms = t + 6000U;
        notify_status();
        return;
    }

    if ((int32_t)(t - s_next_action_ms) < 0) {
        return;
    }

    const gw_modem_status_t prev = s_st;

    switch (s_fsm) {
    case MODEM_ST_PROBE: {
        /* Tu dong do ca 4 to hop (TX/RX chuan & dao nguoc x 115200 & 9600) de chong cam nham day/baud */
        static const struct { int tx; int rx; uint32_t baud; } k_probes[4] = {
            { SIM7670_UART_TX_PIN, SIM7670_UART_RX_PIN, 115200U },
            { SIM7670_UART_RX_PIN, SIM7670_UART_TX_PIN, 115200U },
            { SIM7670_UART_TX_PIN, SIM7670_UART_RX_PIN,   9600U },
            { SIM7670_UART_RX_PIN, SIM7670_UART_TX_PIN,   9600U },
        };
        bool found = false;
        for (uint8_t k = 0U; k < 4U; ++k) {
            const uint8_t ci = (uint8_t)((s_probe_cfg_idx + k) % 4U);
            (void)uart_set_baudrate(SIM7670_UART_NUM, k_probes[ci].baud);
            (void)uart_set_pin(SIM7670_UART_NUM, k_probes[ci].tx, k_probes[ci].rx,
                               UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
            (void)uart_flush_input(SIM7670_UART_NUM);
            s_line_pos = 0U;
            (void)send_at_wait("AT", NULL, NULL, 0U, 120U, false, false);
            if (send_at_wait("AT", NULL, NULL, 0U, 220U, false, false)) {
                s_probe_cfg_idx = ci;
                found = true;
                char d[64];
                snprintf(d, sizeof(d), "A7670C OK TX=IO%d RX=IO%d baud=%lu",
                         k_probes[ci].tx, k_probes[ci].rx, (unsigned long)k_probes[ci].baud);
                emit_dbg(d);
                ESP_LOGI(TAG, "A7670C detected! TX=IO%d RX=IO%d baud=%lu",
                         k_probes[ci].tx, k_probes[ci].rx, (unsigned long)k_probes[ci].baud);
                break;
            }
        }
        if (found) {
            s_st.modem_present = true;
            (void)send_at_wait("ATE0", NULL, NULL, 0U, 300U, false, false);
            (void)send_at_wait("AT+CMEE=2", NULL, NULL, 0U, 300U, false, false);
            (void)send_at_wait("AT+CFUN=1", NULL, NULL, 0U, 1000U, false, false);
            (void)send_at_wait("AT+COPS=3,0", NULL, NULL, 0U, 300U, false, false);
            (void)send_at_wait("AT+CTZU=1", NULL, NULL, 0U, 300U, false, false);
            strlcpy(s_st.operator_name, "Init4G", sizeof(s_st.operator_name));
            s_fsm = MODEM_ST_SIM_CHECK;
            s_next_action_ms = t + 500U;
        } else {
            s_st.modem_present = false;
            s_st.sim_ready = false;
            s_st.net_ok = false;
            s_st.csq = 0U;
            if (s_rx_bytes_total == 0U) {
                strlcpy(s_st.operator_name, "No4G(0B)", sizeof(s_st.operator_name));
            } else {
                snprintf(s_st.operator_name, sizeof(s_st.operator_name), "Bad4G(%luB)",
                         (unsigned long)s_rx_bytes_total);
            }
            s_next_action_ms = t + PROBE_INTERVAL_MS;
        }
        break;
    }

    case MODEM_ST_SIM_CHECK: {
        char line[128];
        if (send_at_wait("AT+CPIN?", "+CPIN:", line, sizeof(line), 600U, false, true) &&
            strstr(line, "READY") != NULL) {
            s_st.sim_ready = true;
            s_apn_idx = 0U;
            strlcpy(s_st.operator_name, "Tim4G", sizeof(s_st.operator_name));
            ESP_LOGI(TAG, "A7670C SIM READY");
            s_fsm = MODEM_ST_NET_REG;
            s_next_action_ms = t + 800U;
        } else {
            s_st.sim_ready = false;
            s_st.net_ok = false;
            strlcpy(s_st.operator_name, "NoSIM", sizeof(s_st.operator_name));
            if (!send_at_wait("AT", NULL, NULL, 0U, 200U, false, false)) {
                s_fsm = MODEM_ST_PROBE;
                strlcpy(s_st.operator_name, "No4G", sizeof(s_st.operator_name));
            }
            s_next_action_ms = t + PROBE_INTERVAL_MS;
        }
        break;
    }

    case MODEM_ST_NET_REG: {
        char real_op[32] = "";
        (void)query_signal_and_operator(real_op, sizeof(real_op));
        const int reg_res = query_registration_and_ip(real_op, true);
        if (reg_res == 2) {
            s_st.net_ok = true;
            s_ready_fail_cnt = 0U;
            if (real_op[0] != '\0') set_operator_clean(real_op);
            else strlcpy(s_st.operator_name, "4G-LTE", sizeof(s_st.operator_name));
            ESP_LOGI(TAG, "A7670C 4G ONLINE: op='%s' CSQ=%u IP=%s",
                     s_st.operator_name, (unsigned)s_st.csq, s_st.ip);
            query_bts_clock();
            s_fsm = MODEM_ST_READY;
            s_next_action_ms = t + POLL_INTERVAL_MS;
        } else if (reg_res == 1) {
            s_st.net_ok = false;
            strlcpy(s_st.operator_name, "NoIP", sizeof(s_st.operator_name));
            s_next_action_ms = t + REG_RETRY_MS;
        } else {
            s_st.net_ok = false;
            strlcpy(s_st.operator_name, "NoSig", sizeof(s_st.operator_name));
            if (!send_at_wait("AT", NULL, NULL, 0U, 400U, false, false)) {
                s_fsm = MODEM_ST_PROBE;
                strlcpy(s_st.operator_name, "No4G", sizeof(s_st.operator_name));
            }
            s_next_action_ms = t + REG_RETRY_MS;
        }
        break;
    }

    case MODEM_ST_READY: {
        char real_op[32] = "";
        if (query_signal_and_operator(real_op, sizeof(real_op)) && real_op[0] != '\0') {
            set_operator_clean(real_op);
        }
        const int reg_res = query_registration_and_ip(real_op, false);
        if (reg_res != 2) {
            s_ready_fail_cnt++;
            char d[64];
            snprintf(d, sizeof(d), "4G READY miss %u/%u (reg=%d)",
                     (unsigned)s_ready_fail_cnt, (unsigned)READY_MAX_FAILS, reg_res);
            emit_dbg(d);
            if (s_ready_fail_cnt >= READY_MAX_FAILS) {
                ESP_LOGW(TAG, "A7670C lost 4G network");
                gw_modem_mqtt_disconnect();
                s_st.net_ok = false;
                s_ready_fail_cnt = 0U;
                strlcpy(s_st.ip, "0.0.0.0", sizeof(s_st.ip));
                s_fsm = MODEM_ST_NET_REG;
                s_next_action_ms = t + REG_RETRY_MS;
            } else {
                s_next_action_ms = t + 3000U;
            }
        } else {
            s_ready_fail_cnt = 0U;
            query_bts_clock();
            s_next_action_ms = t + POLL_INTERVAL_MS;
        }
        break;
    }
    }

    if (!s_first_status_sent || memcmp(&prev, &s_st, sizeof(prev)) != 0) {
        s_first_status_sent = true;
        notify_status();
    }
}
