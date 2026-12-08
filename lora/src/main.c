#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#include "board_config.h"
#include "driver/gpio.h"
#include "driver/rmt_tx.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "gateway_alarm.h"
#include "gateway_protocol.h"
#include "gateway_state.h"
#include "gw_dht11.h"
#include "gw_hmi_uart.h"
#include "gw_limits.h"
#include "gw_net_mqtt.h"
#include "gw_nvs.h"
#include "lora.h"
#include "nvs.h"

#define ACK_PACKET_SIZE            4U
#define APP_QUEUE_LENGTH           24U
#define CONTROL_QUEUE_LENGTH       16U
#define CONFIG_RETRY_ONLINE_MS     3000U
#define CONFIG_RETRY_OFFLINE_MS    15000U
#define POST_TLM_CONFIG_DELAY_MS   60U
#define BATCH_CONFIG_STAGGER_MS    150U
#define CONTROL_RESPONSE_WINDOW_MS 250U
#define HMI_TIME_RESYNC_MS          15000U /* Dong bo lai gio sang HMI moi 15s de khong bi mat dong ho */

static const char *TAG = "gateway";

typedef enum {
    APP_EV_TELEMETRY = 0,
    APP_EV_CONFIG_ACK,
    APP_EV_HEARTBEAT_ACK,
    APP_EV_HMI_SYNC,
    APP_EV_HMI_SET_LIMITS,
    APP_EV_HMI_SET_RELAY,
    APP_EV_HMI_SET_NET,
    APP_EV_HMI_SET_WIFI,
    APP_EV_HMI_WIFI_SCAN,
    APP_EV_MQTT_CONFIG,
    APP_EV_MQTT_RELAY,
    APP_EV_MQTT_GW_CMD,
    APP_EV_MQTT_GW_ENV_CFG,
    APP_EV_HMI_SET_GW_ENV,
    APP_EV_HMI_ALARM_CLEAR,
    APP_EV_MQTT_ALARM_CLEAR,
    APP_EV_GW_DHT,
    APP_EV_NET_CHANGED,
} app_event_type_t;

typedef struct {
    app_event_type_t type;
    uint8_t          node_id;
    gw_telemetry_t   telemetry;
    uint16_t         sequence;
    uint8_t          status;
    int              rssi;
    float            snr;
    gw_limits_t      limits;
    gw_relay_cfg_t   relay_cfg;
    gw_relay_patch_t relay_patch;
    gw_env_limits_t  gw_env_lim;
    int16_t          dht_temp_x10;
    uint16_t         dht_hum_pct;
    bool             dht_ok;
    gw_limits_patch_t patch;
    gw_net_mode_t    net_mode;
    bool             mqtt_en;
    bool             gw_bz;
    bool             has_mode;
    bool             has_mute;
    bool             mute_all;
    gw_hmi_net_action_t net_action;
    char             ssid[33];
    char             pass[65];
} app_event_t;

typedef enum {
    RADIO_CONTROL_CONFIG = 0,
    RADIO_CONTROL_HEARTBEAT,
} radio_control_type_t;

typedef struct {
    radio_control_type_t type;
    uint8_t              node_id;
    uint16_t             sequence;
    uint16_t             pre_delay_ms;
    gw_limits_t          limits;
    uint8_t              relay_ctrl_flags;
} radio_control_t;

static QueueHandle_t s_app_events = NULL;
static QueueHandle_t s_radio_controls = NULL;
static TaskHandle_t s_radio_task = NULL;
static volatile uint16_t s_gw_dht_period_s = 5U;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void post_app_event(const app_event_t *ev)
{
    if (s_app_events != NULL && ev != NULL) {
        if (xQueueSend(s_app_events, ev, pdMS_TO_TICKS(20)) != pdTRUE) {
            ESP_LOGW(TAG, "App event queue full; dropped type=%d", (int)ev->type);
        }
    }
}

/* =========================================================================
 * Callbacks from HMI UART2 & MQTT tasks -> posted to single-owner process task
 * ========================================================================= */
static void cb_hmi_sync(void)
{
    app_event_t ev = { .type = APP_EV_HMI_SYNC };
    post_app_event(&ev);
}

static void cb_hmi_set_limits(uint8_t node_id, const gw_limits_t *limits)
{
    app_event_t ev = {
        .type = APP_EV_HMI_SET_LIMITS,
        .node_id = node_id,
        .limits = *limits,
    };
    post_app_event(&ev);
}

static void cb_hmi_set_relay(uint8_t node_id, const gw_relay_cfg_t *relay_cfg)
{
    if (relay_cfg == NULL) return;
    app_event_t ev = {
        .type = APP_EV_HMI_SET_RELAY,
        .node_id = node_id,
        .relay_cfg = *relay_cfg,
    };
    post_app_event(&ev);
}

static void cb_hmi_set_gw_env(const gw_env_limits_t *limits)
{
    if (limits == NULL) return;
    app_event_t ev = {
        .type = APP_EV_HMI_SET_GW_ENV,
        .gw_env_lim = *limits,
    };
    post_app_event(&ev);
}

static void cb_hmi_set_net(gw_net_mode_t mode, bool mqtt_en, bool gw_bz, gw_hmi_net_action_t action)
{
    app_event_t ev = {
        .type = APP_EV_HMI_SET_NET,
        .net_mode = mode,
        .mqtt_en = mqtt_en,
        .gw_bz = gw_bz,
        .net_action = action,
    };
    post_app_event(&ev);
}

static void cb_hmi_set_wifi(const char *ssid, const char *pass)
{
    app_event_t ev = { .type = APP_EV_HMI_SET_WIFI };
    strlcpy(ev.ssid, ssid, sizeof(ev.ssid));
    strlcpy(ev.pass, pass ? pass : "", sizeof(ev.pass));
    post_app_event(&ev);
}

static void cb_hmi_wifi_scan(void)
{
    app_event_t ev = { .type = APP_EV_HMI_WIFI_SCAN };
    post_app_event(&ev);
}

static void cb_hmi_alarm_clear(uint8_t src)
{
    app_event_t ev = {
        .type = APP_EV_HMI_ALARM_CLEAR,
        .node_id = src,
    };
    post_app_event(&ev);
}

static void cb_mqtt_alarm_clear(uint8_t src)
{
    app_event_t ev = {
        .type = APP_EV_MQTT_ALARM_CLEAR,
        .node_id = src,
    };
    post_app_event(&ev);
}

static void cb_wifi_scan_done(const gw_wifi_ap_t *aps, uint8_t count)
{
    if (count == 0U || aps == NULL) {
        (void)gw_hmi_send_ap(0U, 0U, 0, "--");
    } else {
        for (uint8_t i = 0; i < count; ++i) {
            (void)gw_hmi_send_ap(i, count, aps[i].rssi, aps[i].ssid);
        }
    }
    (void)gw_hmi_send_ack("WIFISCAN", count, 0U);
}

static void cb_mqtt_config(uint8_t node_id, const gw_limits_patch_t *patch)
{
    app_event_t ev = {
        .type = APP_EV_MQTT_CONFIG,
        .node_id = node_id,
        .patch = *patch,
    };
    post_app_event(&ev);
}

static void cb_mqtt_relay(uint8_t node_id, const gw_relay_patch_t *patch)
{
    if (patch == NULL) return;
    app_event_t ev = {
        .type = APP_EV_MQTT_RELAY,
        .node_id = node_id,
        .relay_patch = *patch,
    };
    post_app_event(&ev);
}

static void cb_mqtt_gw_cmd(bool has_mode, gw_net_mode_t mode,
                           bool has_mute, bool mute_all)
{
    app_event_t ev = {
        .type = APP_EV_MQTT_GW_CMD,
        .has_mode = has_mode,
        .net_mode = mode,
        .has_mute = has_mute,
        .mute_all = mute_all,
    };
    post_app_event(&ev);
}

static void cb_mqtt_gw_env_cfg(const gw_env_limits_t *lim)
{
    if (lim == NULL) return;
    app_event_t ev = {
        .type = APP_EV_MQTT_GW_ENV_CFG,
        .gw_env_lim = *lim,
    };
    post_app_event(&ev);
}

static void cb_net_changed(void)
{
    app_event_t ev = { .type = APP_EV_NET_CHANGED };
    post_app_event(&ev);
}

/* =========================================================================
 * LoRa Radio Task (Core 0, high priority)
 * ========================================================================= */
static void IRAM_ATTR lora_dio0_isr(void *argument)
{
    BaseType_t higher_priority_task_woken = pdFALSE;
    (void)argument;
    if (s_radio_task != NULL) {
        vTaskNotifyGiveFromISR(s_radio_task, &higher_priority_task_woken);
        portYIELD_FROM_ISR(higher_priority_task_woken);
    }
}

static esp_err_t init_dio0_interrupt(void)
{
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << LORA_DIO0_PIN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_POSEDGE,
    };
    esp_err_t error = gpio_config(&config);
    if (error != ESP_OK) return error;
    error = gpio_install_isr_service(0);
    if (error != ESP_OK && error != ESP_ERR_INVALID_STATE) return error;
    return gpio_isr_handler_add(LORA_DIO0_PIN, lora_dio0_isr, NULL);
}

static void init_radio(void)
{
    lora_set_frequency(433000000L);
    lora_set_spreading_factor(7);
    lora_set_bandwidth(7);
    lora_set_coding_rate(1);
    lora_set_preamble_length(8);
    lora_set_sync_word(0x12);
    lora_enable_crc();
    lora_receive();
}

static void send_control(const radio_control_t *control)
{
    uint8_t frame[GW_CONFIG_FRAME_SIZE];
    size_t length = 0U;
    if (control->type == RADIO_CONTROL_CONFIG) {
        length = gw_encode_config(frame, sizeof(frame), control->node_id,
                                  control->sequence, &control->limits,
                                  control->relay_ctrl_flags);
        ESP_LOGI(TAG, "LoRa TX 0xC1 -> Node %u seq=%u (per=%us V=%u A=%.1f W=%u T=%u H=%u mask=0x%02X bzN=%u rly=0x%02X)",
                 (unsigned)control->node_id, (unsigned)control->sequence,
                 (unsigned)control->limits.period_s, (unsigned)control->limits.volt_max,
                 (double)control->limits.amp_max_x10 / 10.0, (unsigned)control->limits.watt_max,
                 (unsigned)control->limits.temp_max, (unsigned)control->limits.hum_max,
                 (unsigned)control->limits.en_mask, (unsigned)control->limits.buzzer_node,
                 (unsigned)control->relay_ctrl_flags);
        char d[80];
        snprintf(d, sizeof(d), "LoRa TX 0xC1 N%u seq=%u V=%u bzN=%u rly=%u",
                 (unsigned)control->node_id, (unsigned)control->sequence,
                 (unsigned)control->limits.volt_max, (unsigned)control->limits.buzzer_node,
                 (control->relay_ctrl_flags & GW_CTRL_RELAY_ON) ? 1U : 0U);
        (void)gw_hmi_send_dbg(d);
    } else if (control->type == RADIO_CONTROL_HEARTBEAT) {
        length = gw_encode_heartbeat(frame, sizeof(frame), control->node_id,
                                     GW_MSG_HEARTBEAT, control->sequence);
    }
    if (length > 0U) {
        lora_send_packet(frame, (int)length);
        lora_receive();
    }
}

typedef struct {
    bool             valid;
    app_event_type_t type;
    uint8_t          node_id;
    uint16_t         sequence;
} radio_rx_result_t;

static radio_rx_result_t receive_radio_frame(void)
{
    uint8_t packet[64];
    const int length = lora_receive_packet(packet, sizeof(packet));
    app_event_t ev = {0};
    radio_rx_result_t res = {0};

    if (length <= 0) {
        lora_receive();
        return res;
    }

    if (gw_decode_packet(packet, (size_t)length, &ev.telemetry)) {
        uint8_t ack[ACK_PACKET_SIZE] = {
            GW_PACKET_MAGIC,
            ev.telemetry.node_id,
            (uint8_t)ev.telemetry.seq,
            (uint8_t)(ev.telemetry.seq >> 8U),
        };
        ev.type = APP_EV_TELEMETRY;
        ev.node_id = ev.telemetry.node_id;
        ev.rssi = lora_packet_rssi();
        ev.snr = lora_packet_snr();

        /* Tra ACK LoRa ngay lap tuc truoc khi day sang hang doi xu ly */
        lora_send_packet(ack, sizeof(ack));
        lora_receive();
        (void)xQueueSend(s_app_events, &ev, 0U);
        res.valid = true;
        res.type = APP_EV_TELEMETRY;
        res.node_id = ev.node_id;
        res.sequence = ev.telemetry.seq;
        return res;
    }

    {
        gw_control_ack_t ack;
        if (gw_decode_control_ack(packet, (size_t)length, GW_MSG_CONFIG_ACK, &ack)) {
            ev.type = APP_EV_CONFIG_ACK;
            ev.node_id = ack.node_id;
            ev.sequence = ack.seq;
            ev.status = ack.status;
            (void)xQueueSend(s_app_events, &ev, 0U);
            lora_receive();
            res.valid = true;
            res.type = APP_EV_CONFIG_ACK;
            res.node_id = ack.node_id;
            res.sequence = ack.seq;
            return res;
        }
    }

    {
        gw_heartbeat_t hb;
        if (gw_decode_heartbeat(packet, (size_t)length, GW_MSG_HEARTBEAT_ACK, &hb)) {
            ev.type = APP_EV_HEARTBEAT_ACK;
            ev.node_id = hb.node_id;
            ev.sequence = hb.seq;
            (void)xQueueSend(s_app_events, &ev, 0U);
            lora_receive();
            res.valid = true;
            res.type = APP_EV_HEARTBEAT_ACK;
            res.node_id = hb.node_id;
            res.sequence = hb.seq;
            return res;
        }
    }

    ESP_LOGW(TAG, "Rejected LoRa frame length=%d", length);
    lora_receive();
    return res;
}

static void gateway_radio_task(void *argument)
{
    radio_control_t control;
    (void)argument;
    if (!lora_init()) {
        ESP_LOGE(TAG, "SX127x init failed");
        (void)gw_hmi_send_dbg("LoRa SX1278 init FAIL");
        vTaskDelete(NULL);
        return;
    }
    init_radio();
    ESP_LOGI(TAG, "LoRa ready: 433 MHz SF7 BW125 CR4/5 DIO0 GPIO%d (4-Node)",
             LORA_DIO0_PIN);
    (void)gw_hmi_send_dbg("LoRa SX1278 ready 433MHz");
    (void)esp_task_wdt_add(NULL);

    for (;;) {
        (void)esp_task_wdt_reset();
        TickType_t receive_window = pdMS_TO_TICKS(20U);
        if (!lora_received() && xQueueReceive(s_radio_controls, &control, 0U) == pdTRUE) {
            if (control.pre_delay_ms > 0U) {
                /* Doi Node STM32 on dinh o RX_CONTINUOUS nhung van hung goi Node khac trong luc doi */
                const uint32_t delay_start = now_ms();
                while ((uint32_t)(now_ms() - delay_start) < control.pre_delay_ms) {
                    const uint32_t elapsed = (uint32_t)(now_ms() - delay_start);
                    const uint32_t rem = control.pre_delay_ms - elapsed;
                    const uint32_t slice = (rem < 20U) ? rem : 20U;
                    (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(slice));
                    if (lora_received()) {
                        (void)receive_radio_frame();
                    }
                }
            }
            send_control(&control);
            const app_event_type_t expect_type =
                (control.type == RADIO_CONTROL_CONFIG) ? APP_EV_CONFIG_ACK
                                                       : APP_EV_HEARTBEAT_ACK;
            const uint32_t wait_start = now_ms();
            while ((uint32_t)(now_ms() - wait_start) < CONTROL_RESPONSE_WINDOW_MS) {
                const uint32_t elapsed = (uint32_t)(now_ms() - wait_start);
                const uint32_t rem = CONTROL_RESPONSE_WINDOW_MS - elapsed;
                const uint32_t slice = (rem < 25U) ? rem : 25U;
                (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(slice));
                if (lora_received()) {
                    const radio_rx_result_t rx = receive_radio_frame();
                    /* Chi thoat cua so cho khi nhan dung phan hoi 0xC2/0xC4 cua dung Node & seq */
                    if (rx.valid && rx.type == expect_type &&
                        rx.node_id == control.node_id &&
                        rx.sequence == control.sequence) {
                        break;
                    }
                }
            }
            continue;
        }
        (void)ulTaskNotifyTake(pdTRUE, receive_window);
        if (lora_received()) (void)receive_radio_frame();
    }
}

/* =========================================================================
 * Gateway Coordinator Task (4 Nodes + HMI UART2 + MQTT + Alarm)
 * ========================================================================= */
static bool eval_relay_desired(const gw_relay_cfg_t *rcfg, bool prev_desired)
{
    if (rcfg == NULL) return false;
    if (rcfg->mode == (uint8_t)GW_RELAY_OFF) return false;
    if (rcfg->mode == (uint8_t)GW_RELAY_ON)  return true;
    int64_t epoch = 0;
    if (!gw_net_get_unix_time(&epoch)) {
        /* RTC noi chua dong bo tu Internet -> giu trang thai an toan hien tai */
        return prev_desired;
    }
    time_t t = (time_t)epoch;
    struct tm ti = {0};
    localtime_r(&t, &ti);
    const uint16_t now_min = (uint16_t)(ti.tm_hour * 60 + ti.tm_min);
    return gw_relay_eval_schedule(rcfg, now_min);
}

static uint8_t make_relay_ctrl_flags(const gw_relay_cfg_t *rcfg, bool desired_on, bool reset_trip)
{
    uint8_t flags = 0U;
    if (desired_on) flags |= GW_CTRL_RELAY_ON;
    if (rcfg == NULL || rcfg->auto_cut != 0U) flags |= GW_CTRL_AUTO_CUT;
    if (reset_trip) flags |= GW_CTRL_RESET_TRIP;
    return flags;
}

static void queue_lora_config(uint8_t node_id, const gateway_state_t *st,
                              const gw_limits_t *lim, uint8_t relay_ctrl_flags,
                              uint16_t pre_delay_ms)
{
    radio_control_t control = {
        .type = RADIO_CONTROL_CONFIG,
        .node_id = node_id,
        .pre_delay_ms = pre_delay_ms,
        .limits = *lim,
        .relay_ctrl_flags = relay_ctrl_flags,
    };
    if (gateway_state_config_pending(st, &control.sequence)) {
        (void)xQueueSend(s_radio_controls, &control, 0U);
    }
}

static uint8_t s_gw_env_alarm_mask = 0U;

static uint8_t eval_gw_dht_alarm(bool dht_ok, int16_t temp_x10, uint16_t hum_pct,
                                 const gw_env_limits_t *lim)
{
    if (!dht_ok || lim == NULL) return 0U;
    uint8_t mask = 0U;
    if ((lim->en_mask & GW_LIMIT_MASK_TEMP) && temp_x10 >= (int16_t)(lim->temp_max * 10U)) {
        mask |= GW_LIMIT_MASK_TEMP;
    }
    if ((lim->en_mask & GW_LIMIT_MASK_HUM) && hum_pct >= lim->hum_max) {
        mask |= GW_LIMIT_MASK_HUM;
    }
    return mask;
}

static void update_aggregate_alarm(const gateway_state_t nodes[GW_NODE_COUNT],
                                   const gw_limits_t limits[GW_NODE_COUNT],
                                   bool gw_buzzer_en, uint32_t now)
{
    static uint8_t s_prev_state = 0xFFU;
    bool any_online = false;
    uint8_t combined_alerts = s_gw_env_alarm_mask;
    for (uint8_t i = 0; i < GW_NODE_COUNT; ++i) {
        if (gateway_state_online(&nodes[i], limits[i].period_s, now)) {
            any_online = true;
            combined_alerts |= nodes[i].last_alert_mask;
        }
    }
    const bool gw_has_source = any_online || (s_gw_env_alarm_mask != 0U);
    const bool sound = gateway_alarm_should_sound(gw_has_source, combined_alerts, gw_buzzer_en);
    const uint8_t cur_state = (uint8_t)((gw_has_source ? 1U : 0U) |
                                        (combined_alerts ? 2U : 0U) |
                                        (gw_buzzer_en ? 4U : 0U) |
                                        (sound ? 8U : 0U));
    if (cur_state != s_prev_state) {
        s_prev_state = cur_state;
        char d[80];
        snprintf(d, sizeof(d), "ALM on=%u mask=0x%02X bzGW=%u bzN=%u%u%u%u -> IO3=%u",
                 gw_has_source ? 1U : 0U, (unsigned)combined_alerts,
                 gw_buzzer_en ? 1U : 0U,
                 (unsigned)limits[0].buzzer_node, (unsigned)limits[1].buzzer_node,
                 (unsigned)limits[2].buzzer_node, (unsigned)limits[3].buzzer_node,
                 sound ? 1U : 0U);
        (void)gw_hmi_send_dbg(d);
    }
    gateway_alarm_update(gw_has_source, combined_alerts, gw_buzzer_en, now);
}

static void push_net_to_hmi(void)
{
    gw_net_status_t net;
    gw_net_get_status(&net);
    gateway_alarm_set_net_connected(net.wifi_ok || net.g4_ok, now_ms());
    (void)gw_hmi_send_net(&net);
}

static void apply_node_limits(gw_nvs_config_t *cfg,
                              gateway_state_t nodes[GW_NODE_COUNT],
                              const bool relay_desired[GW_NODE_COUNT],
                              const bool relay_actual[GW_NODE_COUNT],
                              const bool relay_tripped[GW_NODE_COUNT],
                              const bool relay_reset_trip[GW_NODE_COUNT],
                              uint8_t node_id,
                              const gw_limits_t *new_limits,
                              const char *src,
                              uint32_t now,
                              uint32_t *last_net_tx_ms)
{
    if (!gw_node_id_valid(node_id) || new_limits == NULL) return;
    const uint8_t idx = (uint8_t)(node_id - 1U);
    gw_limits_t clean = *new_limits;
    gw_limits_clamp(&clean);

    const bool prev_gw_bz = cfg->gw_buzzer_en;
    cfg->limits[idx] = clean;
    cfg->gw_buzzer_en = (clean.buzzer != 0U);
    const bool gw_bz_changed = (cfg->gw_buzzer_en != prev_gw_bz);

    for (uint8_t i = 0; i < GW_NODE_COUNT; ++i) {
        cfg->limits[i].buzzer = cfg->gw_buzzer_en ? 1U : 0U;
    }

    (void)gw_nvs_save_limits(node_id, &cfg->limits[idx]);
    if (gw_bz_changed) {
        for (uint8_t i = 0; i < GW_NODE_COUNT; ++i) {
            if (i != idx) {
                (void)gw_nvs_save_limits((uint8_t)(i + 1U), &cfg->limits[i]);
            }
        }
        (void)gw_nvs_save_net(cfg->net_mode, cfg->mqtt_en, cfg->gw_buzzer_en);
    }
    gw_net_apply_settings(cfg->net_mode, cfg->mqtt_en, cfg->gw_buzzer_en);

    if (nodes[idx].has_telemetry) {
        nodes[idx].last_alert_mask = gw_alert_mask_with_limits(
            &nodes[idx].last_telemetry, &cfg->limits[idx]);
    }
    update_aggregate_alarm(nodes, cfg->limits, cfg->gw_buzzer_en, now);

    (void)gateway_state_queue_config(&nodes[idx]);
    if (nodes[idx].provisioned) {
        const uint8_t rflags = make_relay_ctrl_flags(&cfg->relay[idx],
                                                     relay_desired[idx],
                                                     relay_reset_trip[idx]);
        queue_lora_config(node_id, &nodes[idx], &cfg->limits[idx], rflags, 0U);
        nodes[idx].last_config_send_ms = now;
    }

    ESP_LOGI(TAG, "Applied limits [%s] Node %u: per=%us V=%u A=%.1f W=%u T=%u H=%u mask=0x%02X bzN=%u bzGW=%u",
             src ? src : "gw", (unsigned)node_id,
             (unsigned)cfg->limits[idx].period_s, (unsigned)cfg->limits[idx].volt_max,
             (double)cfg->limits[idx].amp_max_x10 / 10.0, (unsigned)cfg->limits[idx].watt_max,
             (unsigned)cfg->limits[idx].temp_max, (unsigned)cfg->limits[idx].hum_max,
             (unsigned)cfg->limits[idx].en_mask, (unsigned)cfg->limits[idx].buzzer_node,
             (unsigned)cfg->limits[idx].buzzer);

    /* Dong bo nguoc lai HMI & Node-RED (config_state retained) */
    (void)gw_hmi_send_lim(node_id, &cfg->limits[idx]);
    gw_net_publish_config_state(node_id, &cfg->limits[idx], &cfg->relay[idx],
                                relay_actual[idx], relay_tripped[idx], src, false);
    if (gw_bz_changed) {
        for (uint8_t i = 0; i < GW_NODE_COUNT; ++i) {
            if (i != idx) {
                (void)gw_hmi_send_lim((uint8_t)(i + 1U), &cfg->limits[i]);
                gw_net_publish_config_state((uint8_t)(i + 1U), &cfg->limits[i], &cfg->relay[i],
                                            relay_actual[i], relay_tripped[i],
                                            src, nodes[i].config_synced);
            }
        }
        push_net_to_hmi();
        if (last_net_tx_ms != NULL) *last_net_tx_ms = now;
        gw_net_publish_gw_state(src);
    }
}

static void apply_node_relay(gw_nvs_config_t *cfg,
                             gateway_state_t nodes[GW_NODE_COUNT],
                             bool relay_desired[GW_NODE_COUNT],
                             bool relay_actual[GW_NODE_COUNT],
                             bool relay_tripped[GW_NODE_COUNT],
                             bool relay_reset_trip[GW_NODE_COUNT],
                             uint8_t node_id,
                             const gw_relay_cfg_t *new_relay,
                             const char *src,
                             uint32_t now)
{
    if (!gw_node_id_valid(node_id) || new_relay == NULL) return;
    const uint8_t idx = (uint8_t)(node_id - 1U);
    gw_relay_cfg_t clean = *new_relay;
    gw_relay_clamp(&clean);

    cfg->relay[idx] = clean;
    (void)gw_nvs_save_relay(node_id, &cfg->relay[idx]);

    relay_desired[idx] = eval_relay_desired(&cfg->relay[idx], relay_desired[idx]);
    /* Nguoi dung chu dong chinh Relay -> gui co reset_trip de mo khoa neu truoc do bi tu ngat */
    relay_reset_trip[idx] = true;
    if (!relay_desired[idx] || !cfg->relay[idx].auto_cut) {
        relay_tripped[idx] = false;
    }

    (void)gateway_state_queue_config(&nodes[idx]);
    if (nodes[idx].provisioned) {
        const uint8_t rflags = make_relay_ctrl_flags(&cfg->relay[idx],
                                                     relay_desired[idx],
                                                     relay_reset_trip[idx]);
        queue_lora_config(node_id, &nodes[idx], &cfg->limits[idx], rflags, 0U);
        nodes[idx].last_config_send_ms = now;
    }

    ESP_LOGI(TAG, "Applied relay [%s] Node %u: mode=%u des=%u cut=%u %02u:%02u->%02u:%02u",
             src ? src : "gw", (unsigned)node_id, (unsigned)clean.mode,
             relay_desired[idx] ? 1U : 0U, (unsigned)clean.auto_cut,
             (unsigned)(clean.on_min / 60U), (unsigned)(clean.on_min % 60U),
             (unsigned)(clean.off_min / 60U), (unsigned)(clean.off_min % 60U));

    (void)gw_hmi_send_relay(node_id, &cfg->relay[idx], relay_actual[idx], relay_tripped[idx]);
    gw_net_publish_config_state(node_id, &cfg->limits[idx], &cfg->relay[idx],
                                relay_actual[idx], relay_tripped[idx], src, false);
}

static void push_time_to_hmi(uint32_t now, uint32_t *last_time_tx_ms)
{
    int64_t epoch = 0;
    if (gw_net_get_unix_time(&epoch)) {
        if (gw_hmi_send_time(epoch) == ESP_OK && last_time_tx_ms != NULL) {
            *last_time_tx_ms = now;
        }
    }
}

/* =========================================================================
 * So cai goc san luong dien nang 30 ngay (luu NVS, dong bo HMI + MQTT)
 * ========================================================================= */
#define GW_KWH_DAYS          30U
#define GW_KWH_HMI_DAYS      7U
#define GW_KWH_MQTT_MAX_DAYS 14U
#define GW_KWH_NVS_NS        "gw_kwh"
#define GW_KWH_NVS_KEY       "ledger_v1"

typedef struct {
    uint32_t ymd;
    uint32_t wh[GW_NODE_COUNT];
} gw_kwh_day_t;

typedef struct {
    gw_kwh_day_t days[GW_KWH_DAYS];
    uint32_t     last_wh[GW_NODE_COUNT];
    uint8_t      has_last[GW_NODE_COUNT];
} gw_kwh_ledger_t;

static gw_kwh_ledger_t s_kwh = {0};
static uint32_t s_kwh_unsaved_wh = 0U;
static uint32_t s_kwh_last_mqtt_ms = 0U;

static void gw_kwh_load_nvs(void)
{
    memset(&s_kwh, 0, sizeof(s_kwh));
    nvs_handle_t h;
    if (nvs_open(GW_KWH_NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    size_t len = sizeof(s_kwh);
    if (nvs_get_blob(h, GW_KWH_NVS_KEY, &s_kwh, &len) != ESP_OK || len != sizeof(s_kwh)) {
        memset(&s_kwh, 0, sizeof(s_kwh));
    }
    nvs_close(h);
}

static void gw_kwh_save_nvs(void)
{
    nvs_handle_t h;
    if (nvs_open(GW_KWH_NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_blob(h, GW_KWH_NVS_KEY, &s_kwh, sizeof(s_kwh)) == ESP_OK) {
        (void)nvs_commit(h);
    }
    nvs_close(h);
}

static uint32_t gw_kwh_today_ymd(void)
{
    int64_t epoch = 0;
    if (!gw_net_get_unix_time(&epoch)) return 0U;
    time_t t = (time_t)epoch;
    struct tm ti = {0};
    localtime_r(&t, &ti);
    return (uint32_t)(ti.tm_year + 1900) * 10000U +
           (uint32_t)(ti.tm_mon + 1) * 100U +
           (uint32_t)ti.tm_mday;
}

static bool gw_kwh_ensure_today(uint32_t today_ymd)
{
    if (today_ymd == 0U) return false;
    gw_kwh_day_t *cur = &s_kwh.days[GW_KWH_DAYS - 1U];
    if (cur->ymd == today_ymd) return false;
    if (cur->ymd == 0U) {
        cur->ymd = today_ymd;
        return true;
    }
    if (today_ymd > cur->ymd) {
        memmove(&s_kwh.days[0], &s_kwh.days[1], sizeof(gw_kwh_day_t) * (GW_KWH_DAYS - 1U));
        memset(cur, 0, sizeof(*cur));
        cur->ymd = today_ymd;
        return true;
    }
    return false;
}

static void gw_kwh_push_hmi_all(void)
{
    const uint32_t today = gw_kwh_today_ymd();
    if (today != 0U && gw_kwh_ensure_today(today)) {
        gw_kwh_save_nvs();
    }
    for (uint8_t i = 0U; i < GW_KWH_HMI_DAYS; ++i) {
        const gw_kwh_day_t *d = &s_kwh.days[GW_KWH_DAYS - GW_KWH_HMI_DAYS + i];
        (void)gw_hmi_send_kwh(i, d->ymd, d->wh);
    }
}

static void gw_kwh_publish_mqtt(uint32_t now)
{
    char json[436];
    size_t pos = (size_t)snprintf(json, sizeof(json), "{\"d\":[");
    bool first = true;
    const uint8_t start = (uint8_t)(GW_KWH_DAYS - GW_KWH_MQTT_MAX_DAYS);
    for (uint8_t i = start; i < GW_KWH_DAYS; ++i) {
        const gw_kwh_day_t *d = &s_kwh.days[i];
        if (d->ymd < 20000101U) continue;
        char item[64];
        const int n = snprintf(item, sizeof(item), "%s[%lu,%lu,%lu,%lu,%lu]",
                               first ? "" : ",",
                               (unsigned long)d->ymd,
                               (unsigned long)d->wh[0], (unsigned long)d->wh[1],
                               (unsigned long)d->wh[2], (unsigned long)d->wh[3]);
        if (n <= 0 || pos + (size_t)n + 4U >= sizeof(json)) break;
        memcpy(&json[pos], item, (size_t)n);
        pos += (size_t)n;
        first = false;
    }
    json[pos++] = ']';
    json[pos++] = '}';
    json[pos] = '\0';
    gw_net_publish_gw_energy(json);
    s_kwh_last_mqtt_ms = now;
}

static void gw_kwh_on_telemetry(uint8_t idx, uint32_t energy_wh, uint32_t now)
{
    if (idx >= GW_NODE_COUNT) return;
    const uint32_t today = gw_kwh_today_ymd();
    bool need_save = (today != 0U) && gw_kwh_ensure_today(today);
    bool updated = need_save;

    if (s_kwh.has_last[idx]) {
        if (energy_wh > s_kwh.last_wh[idx]) {
            const uint32_t delta = energy_wh - s_kwh.last_wh[idx];
            if (delta < 50000U) {
                s_kwh.days[GW_KWH_DAYS - 1U].wh[idx] += delta;
                s_kwh_unsaved_wh += delta;
                updated = true;
                if (s_kwh_unsaved_wh >= 10U) {
                    s_kwh_unsaved_wh = 0U;
                    need_save = true;
                }
            }
        }
    } else {
        need_save = true;
    }
    s_kwh.last_wh[idx] = energy_wh;
    s_kwh.has_last[idx] = 1U;

    if (need_save) {
        gw_kwh_save_nvs();
    }
    if (updated) {
        const gw_kwh_day_t *cur = &s_kwh.days[GW_KWH_DAYS - 1U];
        (void)gw_hmi_send_kwh((uint8_t)(GW_KWH_HMI_DAYS - 1U), cur->ymd, cur->wh);
        if (s_kwh_last_mqtt_ms == 0U || (uint32_t)(now - s_kwh_last_mqtt_ms) >= 15000U) {
            gw_kwh_publish_mqtt(now);
        }
    }
}

static void gateway_process_task(void *argument)
{
    gw_nvs_config_t cfg = *(const gw_nvs_config_t *)argument;
    gateway_state_t nodes[GW_NODE_COUNT];
    bool relay_desired[GW_NODE_COUNT] = {false};
    bool relay_actual[GW_NODE_COUNT] = {false};
    bool relay_tripped[GW_NODE_COUNT] = {false};
    bool relay_reset_trip[GW_NODE_COUNT] = {false};
    app_event_t ev;
    uint32_t last_net_tx_ms = 0U;
    uint32_t last_time_tx_ms = 0U;
    uint32_t last_sched_check_ms = 0U;
    bool prev_mqtt_ok = false;
    bool time_pushed_once = false;
    bool gw_dht_ever_ok = false;
    bool gw_dht_ok = false;
    int16_t gw_dht_temp_x10 = 0;
    uint16_t gw_dht_hum_pct = 0U;
    uint8_t gw_dht_fails = 0U;

    const uint32_t boot_ms = now_ms();
    gw_kwh_load_nvs();
    for (uint8_t i = 0; i < GW_NODE_COUNT; ++i) {
        /* Node 01 mac dinh co phan cung thuc; Node 02..04 tu kich hoat khi co goi LoRa.
         * Lech pha moc heartbeat ban dau (1.5s/Node) de tranh 4 Node ping dong loat. */
        gateway_state_init(&nodes[i], (i == 0U), boot_ms);
        nodes[i].last_heartbeat_ms = boot_ms - (uint32_t)i * 1500U;
        relay_desired[i] = eval_relay_desired(&cfg.relay[i], false);
        /* Moi Node khi len song lan dau se tu dong nhan cau hinh NVS tu Gateway */
        (void)gateway_state_queue_config(&nodes[i]);
    }
    gateway_alarm_update(false, 0U, cfg.gw_buzzer_en, boot_ms);
    (void)esp_task_wdt_add(NULL);

    for (;;) {
        (void)esp_task_wdt_reset();
        const uint32_t now = now_ms();
        if (xQueueReceive(s_app_events, &ev, pdMS_TO_TICKS(100U)) == pdTRUE) {
            switch (ev.type) {
            case APP_EV_TELEMETRY: {
                const uint8_t idx = (uint8_t)(ev.node_id - 1U);
                const bool was_seen = nodes[idx].has_seen_node;
                const bool was_online = gateway_state_online(&nodes[idx], cfg.limits[idx].period_s, now);
                const bool seq_reset = nodes[idx].rx.has_sequence &&
                                       (ev.telemetry.seq <= 2U && nodes[idx].rx.last_sequence > 2U);
                const bool wdg_reset = (ev.telemetry.status & GW_STM_ST_WDG_RESET) != 0U;

                const gw_sequence_result_t res = gateway_state_on_telemetry(
                    &nodes[idx], ev.telemetry.seq, now);
                if (res == GW_SEQUENCE_NEW) {
                    nodes[idx].has_telemetry = true;
                    nodes[idx].last_telemetry = ev.telemetry;
                    nodes[idx].last_rssi = ev.rssi;
                    nodes[idx].last_snr = ev.snr;
                    nodes[idx].last_alert_mask = gw_alert_mask_with_limits(
                        &ev.telemetry, &cfg.limits[idx]);

                    if (ev.telemetry.has_relay_state) {
                        const bool act_on = (ev.telemetry.relay_state & GW_RELAY_ST_ON) != 0U;
                        const bool tripped = (ev.telemetry.relay_state & GW_RELAY_ST_TRIPPED) != 0U;
                        /* Neu Gateway vua reboot chua kip dong bo gio NTP/4G ma Node o mode AUTO:
                         * tam giu trang thai den hien tai cua Node de khong gui 0xC1 tat den oan. */
                        if (cfg.relay[idx].mode == (uint8_t)GW_RELAY_AUTO &&
                            !gw_net_get_unix_time(NULL)) {
                            relay_desired[idx] = act_on;
                        }
                        if (act_on != relay_actual[idx] || tripped != relay_tripped[idx]) {
                            relay_actual[idx] = act_on;
                            relay_tripped[idx] = tripped;
                            (void)gw_hmi_send_relay(ev.node_id, &cfg.relay[idx], act_on, tripped);
                            gw_net_publish_config_state(ev.node_id, &cfg.limits[idx], &cfg.relay[idx],
                                                        act_on, tripped, "node", nodes[idx].config_synced);
                            if (tripped) {
                                char d[64];
                                snprintf(d, sizeof(d), "N%02u: Den tu ngat qua tai!", (unsigned)ev.node_id);
                                (void)gw_hmi_send_dbg(d);
                            }
                        }
                    }

                    (void)gw_hmi_send_tlm(&ev.telemetry, ev.rssi, ev.snr);
                    if ((ev.telemetry.status & GW_STM_ST_PZEM_FAIL) == 0U) {
                        gw_kwh_on_telemetry(idx, ev.telemetry.energy_wh, now);
                    }
                    {
                        static uint8_t s_prev_raw_st[GW_NODE_COUNT] = { 0xFFU, 0xFFU, 0xFFU, 0xFFU };
                        if (ev.telemetry.status != s_prev_raw_st[idx]) {
                            s_prev_raw_st[idx] = ev.telemetry.status;
                            char d[56];
                            snprintf(d, sizeof(d), "Node %u raw_st=0x%02X (overV=%u)",
                                     (unsigned)ev.node_id, (unsigned)ev.telemetry.status,
                                     (ev.telemetry.status & GW_STM_ST_OVER_VOLTAGE) ? 1U : 0U);
                            (void)gw_hmi_send_dbg(d);
                        }
                    }
                    gw_net_publish_telemetry(&ev.telemetry, ev.rssi, ev.snr,
                                             &cfg.relay[idx], relay_actual[idx], relay_tripped[idx]);
                    update_aggregate_alarm(nodes, cfg.limits, cfg.gw_buzzer_en, now);

                    /* Tu dong re-sync cau hinh NVS khi Node moi khoi dong / reboot / reconnect */
                    if (!was_seen || !was_online || seq_reset || wdg_reset) {
                        nodes[idx].config_synced = false;
                        if (!nodes[idx].config_pending) {
                            (void)gateway_state_queue_config(&nodes[idx]);
                            ESP_LOGI(TAG, "Node %u boot/reconnect (seq=%u) -> queued NVS config sync",
                                     (unsigned)ev.node_id, (unsigned)ev.telemetry.seq);
                        }
                    } else if (!nodes[idx].config_synced && !nodes[idx].config_pending) {
                        (void)gateway_state_queue_config(&nodes[idx]);
                    }

                    /* Cua so vang sau telemetry ACK: STM32 chac chan dang o RX_CONTINUOUS -> gui 0xC1 ngay! */
                    if (gateway_state_config_pending(&nodes[idx], NULL)) {
                        const uint8_t rflags = make_relay_ctrl_flags(&cfg.relay[idx],
                                                                     relay_desired[idx],
                                                                     relay_reset_trip[idx]);
                        queue_lora_config(ev.node_id, &nodes[idx], &cfg.limits[idx], rflags,
                                          POST_TLM_CONFIG_DELAY_MS);
                        nodes[idx].last_config_send_ms = now;
                    }
                }
                break;
            }

            case APP_EV_CONFIG_ACK: {
                if (gw_node_id_valid(ev.node_id) && ev.status == GW_REPLY_OK) {
                    const uint8_t idx = (uint8_t)(ev.node_id - 1U);
                    if (gateway_state_accept_config_ack(&nodes[idx], ev.sequence)) {
                        char d[48];
                        snprintf(d, sizeof(d), "LoRa RX 0xC2 N%u ACK OK seq=%u",
                                 (unsigned)ev.node_id, (unsigned)ev.sequence);
                        (void)gw_hmi_send_dbg(d);
                        ESP_LOGI(TAG, "LoRa RX 0xC2 <- Node %u ACKed config seq=%u",
                                 (unsigned)ev.node_id, (unsigned)ev.sequence);
                        relay_reset_trip[idx] = false;
                        (void)gw_hmi_send_ack("NODESYNC", ev.node_id, 0U);
                        gw_net_publish_config_state(ev.node_id, &cfg.limits[idx], &cfg.relay[idx],
                                                    relay_actual[idx], relay_tripped[idx], "node", true);
                    }
                }
                break;
            }

            case APP_EV_HEARTBEAT_ACK: {
                if (gw_node_id_valid(ev.node_id)) {
                    const uint8_t idx = (uint8_t)(ev.node_id - 1U);
                    (void)gateway_state_accept_heartbeat(&nodes[idx], ev.sequence, now);
                }
                break;
            }

            case APP_EV_HMI_SYNC: {
                push_net_to_hmi();
                last_net_tx_ms = now;
                push_time_to_hmi(now, &last_time_tx_ms);
                if (gw_net_get_unix_time(NULL)) {
                    time_pushed_once = true;
                }
                for (uint8_t i = 0; i < GW_NODE_COUNT; ++i) {
                    const uint8_t nid = (uint8_t)(i + 1U);
                    (void)gw_hmi_send_lim(nid, &cfg.limits[i]);
                    (void)gw_hmi_send_relay(nid, &cfg.relay[i], relay_actual[i], relay_tripped[i]);
                    if (nodes[i].has_telemetry &&
                        gateway_state_online(&nodes[i], cfg.limits[i].period_s, now)) {
                        (void)gw_hmi_send_tlm(&nodes[i].last_telemetry,
                                              nodes[i].last_rssi, nodes[i].last_snr);
                    } else if (nodes[i].provisioned &&
                               gateway_state_offline_due(&nodes[i], cfg.limits[i].period_s, now)) {
                        (void)gw_hmi_send_off(nid);
                    }
                    if (nodes[i].config_synced) {
                        (void)gw_hmi_send_ack("NODESYNC", nid, 0U);
                    }
                }
                (void)gw_hmi_send_gw_lim(&cfg.gw_env_lim);
                if (gw_dht_ever_ok || gw_dht_fails >= 3U) {
                    (void)gw_hmi_send_gw_env(gw_dht_temp_x10, gw_dht_hum_pct,
                                             gw_dht_ok ? 0U : GW_HMI_ST_DHT_ERR);
                }
                gw_kwh_push_hmi_all();
                (void)gw_hmi_send_ack("SYNC", 0U, 0U);
                break;
            }

            case APP_EV_HMI_SET_GW_ENV: {
                cfg.gw_env_lim = ev.gw_env_lim;
                gw_env_limits_clamp(&cfg.gw_env_lim);
                s_gw_dht_period_s = cfg.gw_env_lim.period_s;
                (void)gw_nvs_save_gw_env_limits(&cfg.gw_env_lim);
                s_gw_env_alarm_mask = eval_gw_dht_alarm(gw_dht_ok, gw_dht_temp_x10, gw_dht_hum_pct,
                                                        &cfg.gw_env_lim);
                update_aggregate_alarm(nodes, cfg.limits, cfg.gw_buzzer_en, now);
                (void)gw_hmi_send_gw_lim(&cfg.gw_env_lim);
                gw_net_publish_gw_env_config(&cfg.gw_env_lim, "hmi");
                (void)gw_hmi_send_ack("GWSET", 0U, 0U);
                ESP_LOGI(TAG, "Gateway DHT limits updated [hmi]: per=%us T=%u H=%u mask=0x%02X",
                         (unsigned)cfg.gw_env_lim.period_s, (unsigned)cfg.gw_env_lim.temp_max,
                         (unsigned)cfg.gw_env_lim.hum_max, (unsigned)cfg.gw_env_lim.en_mask);
                break;
            }

            case APP_EV_MQTT_GW_ENV_CFG: {
                cfg.gw_env_lim = ev.gw_env_lim;
                gw_env_limits_clamp(&cfg.gw_env_lim);
                s_gw_dht_period_s = cfg.gw_env_lim.period_s;
                (void)gw_nvs_save_gw_env_limits(&cfg.gw_env_lim);
                s_gw_env_alarm_mask = eval_gw_dht_alarm(gw_dht_ok, gw_dht_temp_x10, gw_dht_hum_pct,
                                                        &cfg.gw_env_lim);
                update_aggregate_alarm(nodes, cfg.limits, cfg.gw_buzzer_en, now);
                (void)gw_hmi_send_gw_lim(&cfg.gw_env_lim);
                gw_net_publish_gw_env_config(&cfg.gw_env_lim, "gw");
                ESP_LOGI(TAG, "Gateway DHT limits updated [web]: per=%us T=%u H=%u mask=0x%02X",
                         (unsigned)cfg.gw_env_lim.period_s, (unsigned)cfg.gw_env_lim.temp_max,
                         (unsigned)cfg.gw_env_lim.hum_max, (unsigned)cfg.gw_env_lim.en_mask);
                break;
            }

            case APP_EV_GW_DHT: {
                if (ev.dht_ok) {
                    gw_dht_temp_x10 = ev.dht_temp_x10;
                    gw_dht_hum_pct = ev.dht_hum_pct;
                    gw_dht_ok = true;
                    gw_dht_ever_ok = true;
                    gw_dht_fails = 0U;
                    ESP_LOGI(TAG, "GW DHT11 (IO%d): T=%.1fC H=%u%%",
                             GATEWAY_DHT11_PIN, (double)ev.dht_temp_x10 / 10.0,
                             (unsigned)ev.dht_hum_pct);
                } else {
                    if (gw_dht_fails < 255U) gw_dht_fails++;
                    if (gw_dht_fails >= 3U) {
                        gw_dht_ok = false;
                        if (gw_dht_fails == 3U || (gw_dht_fails % 12U) == 0U) {
                            ESP_LOGW(TAG, "GW DHT11 (IO%d) read fail x%u",
                                     GATEWAY_DHT11_PIN, (unsigned)gw_dht_fails);
                        }
                    }
                }
                const uint8_t prev_gw_al = s_gw_env_alarm_mask;
                s_gw_env_alarm_mask = eval_gw_dht_alarm(gw_dht_ok, gw_dht_temp_x10, gw_dht_hum_pct,
                                                        &cfg.gw_env_lim);
                if (s_gw_env_alarm_mask != prev_gw_al) {
                    update_aggregate_alarm(nodes, cfg.limits, cfg.gw_buzzer_en, now);
                }
                if (gw_dht_ever_ok || gw_dht_fails >= 3U) {
                    (void)gw_hmi_send_gw_env(gw_dht_temp_x10, gw_dht_hum_pct,
                                             gw_dht_ok ? 0U : GW_HMI_ST_DHT_ERR);
                    gw_net_publish_gw_env(gw_dht_temp_x10, gw_dht_hum_pct,
                                          gw_dht_ok, s_gw_env_alarm_mask);
                }
                break;
            }

            case APP_EV_HMI_SET_LIMITS: {
                if (!gw_node_id_valid(ev.node_id)) break;
                apply_node_limits(&cfg, nodes, relay_desired, relay_actual,
                                  relay_tripped, relay_reset_trip,
                                  ev.node_id, &ev.limits, "hmi",
                                  now, &last_net_tx_ms);
                (void)gw_hmi_send_ack("SET", ev.node_id, 0U);
                break;
            }

            case APP_EV_HMI_SET_RELAY: {
                if (!gw_node_id_valid(ev.node_id)) break;
                apply_node_relay(&cfg, nodes, relay_desired, relay_actual,
                                 relay_tripped, relay_reset_trip,
                                 ev.node_id, &ev.relay_cfg, "hmi", now);
                (void)gw_hmi_send_ack("RLYSET", ev.node_id, 0U);
                break;
            }

            case APP_EV_HMI_SET_NET: {
                const bool mute_req = (ev.net_action == GW_HMI_NET_ACTION_MUTE_BUZZER);
                const bool prev_bz = cfg.gw_buzzer_en;
                cfg.net_mode = ev.net_mode;
                cfg.mqtt_en = ev.mqtt_en;
                cfg.gw_buzzer_en = mute_req ? false : ev.gw_bz;
                const bool unmute_req = (!mute_req && cfg.gw_buzzer_en && !prev_bz);
                uint16_t net_stagger = 0U;
                for (uint8_t i = 0; i < GW_NODE_COUNT; ++i) {
                    cfg.limits[i].buzzer = cfg.gw_buzzer_en ? 1U : 0U;
                    if (mute_req) {
                        /* Bam TAT COI tren man hinh -> tat luon coi Node STM32 (PC14) */
                        cfg.limits[i].buzzer_node = 0U;
                    } else if (unmute_req) {
                        /* Bam BAT lai nut COI tong tren Trang chu -> bat lai ca coi Node STM32 (PC14) */
                        cfg.limits[i].buzzer_node = 1U;
                    }
                    if (mute_req || unmute_req || cfg.gw_buzzer_en != prev_bz) {
                        (void)gw_nvs_save_limits((uint8_t)(i + 1U), &cfg.limits[i]);
                        if (mute_req || unmute_req) {
                            (void)gateway_state_queue_config(&nodes[i]);
                            if (nodes[i].provisioned) {
                                const uint8_t rflags = make_relay_ctrl_flags(&cfg.relay[i],
                                                                             relay_desired[i],
                                                                             relay_reset_trip[i]);
                                queue_lora_config((uint8_t)(i + 1U), &nodes[i],
                                                  &cfg.limits[i], rflags, net_stagger);
                                net_stagger = BATCH_CONFIG_STAGGER_MS;
                                nodes[i].last_config_send_ms = now;
                            }
                        }
                        (void)gw_hmi_send_lim((uint8_t)(i + 1U), &cfg.limits[i]);
                        gw_net_publish_config_state((uint8_t)(i + 1U), &cfg.limits[i], &cfg.relay[i],
                                                    relay_actual[i], relay_tripped[i],
                                                    "hmi", nodes[i].config_synced);
                    }
                }
                (void)gw_nvs_save_net(cfg.net_mode, cfg.mqtt_en, cfg.gw_buzzer_en);
                gw_net_apply_settings(cfg.net_mode, cfg.mqtt_en, cfg.gw_buzzer_en);
                if (ev.net_action == GW_HMI_NET_ACTION_RECONNECT_WIFI) {
                    gw_net_request_wifi_reconnect();
                } else if (ev.net_action == GW_HMI_NET_ACTION_RESET_4G) {
                    gw_net_request_4g_reset();
                }
                update_aggregate_alarm(nodes, cfg.limits, cfg.gw_buzzer_en, now);
                push_net_to_hmi();
                last_net_tx_ms = now;
                gw_net_publish_gw_state("hmi");
                (void)gw_hmi_send_ack("NETSET", 0U, 0U);
                break;
            }

            case APP_EV_HMI_SET_WIFI: {
                strlcpy(cfg.wifi_ssid, ev.ssid, sizeof(cfg.wifi_ssid));
                strlcpy(cfg.wifi_pass, ev.pass, sizeof(cfg.wifi_pass));
                if (cfg.net_mode == GW_NET_MODE_OFF || cfg.net_mode == GW_NET_MODE_4G) {
                    cfg.net_mode = GW_NET_MODE_WIFI;
                    (void)gw_nvs_save_net(cfg.net_mode, cfg.mqtt_en, cfg.gw_buzzer_en);
                }
                (void)gw_nvs_save_wifi(cfg.wifi_ssid, cfg.wifi_pass);
                gw_net_set_wifi_credentials(cfg.wifi_ssid, cfg.wifi_pass);
                push_net_to_hmi();
                last_net_tx_ms = now;
                gw_net_publish_gw_state("hmi");
                (void)gw_hmi_send_ack("WIFISET", 0U, 0U);
                break;
            }

            case APP_EV_HMI_WIFI_SCAN: {
                gw_net_request_wifi_scan();
                break;
            }

            case APP_EV_HMI_ALARM_CLEAR: {
                ESP_LOGI(TAG, "Alarm log clear [hmi] -> forwarding to Web MQTT (src=%u)",
                         (unsigned)ev.node_id);
                gw_net_publish_alarm_clear(ev.node_id, "hmi");
                (void)gw_hmi_send_ack("ALMCLEAR", ev.node_id, 0U);
                break;
            }

            case APP_EV_MQTT_ALARM_CLEAR: {
                ESP_LOGI(TAG, "Alarm log clear [web] -> forwarding to HMI UART2 (src=%u)",
                         (unsigned)ev.node_id);
                (void)gw_hmi_send_alarm_clear(ev.node_id);
                break;
            }

            case APP_EV_MQTT_CONFIG: {
                if (!gw_node_id_valid(ev.node_id) || ev.patch.field_mask == 0U) break;
                const uint8_t idx = (uint8_t)(ev.node_id - 1U);
                gw_limits_t merged = cfg.limits[idx];
                gw_limits_apply_patch(&merged, &ev.patch);
                apply_node_limits(&cfg, nodes, relay_desired, relay_actual,
                                  relay_tripped, relay_reset_trip,
                                  ev.node_id, &merged, "web",
                                  now, &last_net_tx_ms);
                break;
            }

            case APP_EV_MQTT_RELAY: {
                if (!gw_node_id_valid(ev.node_id)) break;
                const uint8_t idx = (uint8_t)(ev.node_id - 1U);
                gw_relay_cfg_t merged = cfg.relay[idx];
                gw_relay_apply_patch(&merged, &ev.relay_patch);
                apply_node_relay(&cfg, nodes, relay_desired, relay_actual,
                                 relay_tripped, relay_reset_trip,
                                 ev.node_id, &merged, "web", now);
                break;
            }

            case APP_EV_MQTT_GW_CMD: {
                bool cfg_changed = false;
                if (ev.has_mode && ev.net_mode != GW_NET_MODE_OFF) {
                    cfg.net_mode = ev.net_mode;
                    cfg_changed = true;
                }
                if (ev.has_mute) {
                    const bool next_bz = !ev.mute_all;
                    cfg.gw_buzzer_en = next_bz;
                    cfg_changed = true;
                    uint16_t mute_stagger = 0U;
                    for (uint8_t i = 0; i < GW_NODE_COUNT; ++i) {
                        cfg.limits[i].buzzer = next_bz ? 1U : 0U;
                        cfg.limits[i].buzzer_node = next_bz ? 1U : 0U;
                        (void)gw_nvs_save_limits((uint8_t)(i + 1U), &cfg.limits[i]);
                        (void)gateway_state_queue_config(&nodes[i]);
                        if (nodes[i].provisioned) {
                            const uint8_t rflags = make_relay_ctrl_flags(&cfg.relay[i],
                                                                         relay_desired[i],
                                                                         relay_reset_trip[i]);
                            queue_lora_config((uint8_t)(i + 1U), &nodes[i],
                                              &cfg.limits[i], rflags, mute_stagger);
                            mute_stagger = BATCH_CONFIG_STAGGER_MS;
                            nodes[i].last_config_send_ms = now;
                        }
                        (void)gw_hmi_send_lim((uint8_t)(i + 1U), &cfg.limits[i]);
                        gw_net_publish_config_state((uint8_t)(i + 1U), &cfg.limits[i], &cfg.relay[i],
                                                    relay_actual[i], relay_tripped[i],
                                                    "web", false);
                    }
                }
                if (cfg_changed) {
                    (void)gw_nvs_save_net(cfg.net_mode, cfg.mqtt_en, cfg.gw_buzzer_en);
                    gw_net_apply_settings(cfg.net_mode, cfg.mqtt_en, cfg.gw_buzzer_en);
                    update_aggregate_alarm(nodes, cfg.limits, cfg.gw_buzzer_en, now);
                    push_net_to_hmi();
                    last_net_tx_ms = now;
                    gw_net_publish_gw_state("web");
                }
                break;
            }

            case APP_EV_NET_CHANGED: {
                gw_net_status_t ns;
                gw_net_get_status(&ns);
                gateway_alarm_set_net_connected(ns.wifi_ok || ns.g4_ok, now);
                (void)gw_hmi_send_net(&ns);
                last_net_tx_ms = now;
                if (!time_pushed_once && gw_net_get_unix_time(NULL)) {
                    push_time_to_hmi(now, &last_time_tx_ms);
                    time_pushed_once = true;
                }
                if (ns.mqtt_ok && !prev_mqtt_ok) {
                    /* Dong bo cau hinh hien tai trong NVS len Node-RED qua config_state + gateway/state */
                    for (uint8_t i = 0; i < GW_NODE_COUNT; ++i) {
                        gw_net_publish_config_state((uint8_t)(i + 1U), &cfg.limits[i], &cfg.relay[i],
                                                    relay_actual[i], relay_tripped[i],
                                                    "gw", nodes[i].config_synced);
                    }
                    gw_net_publish_gw_state("gw");
                    gw_net_publish_gw_env_config(&cfg.gw_env_lim, "gw");
                    gw_kwh_publish_mqtt(now);
                } else if (ns.mqtt_ok) {
                    gw_net_publish_gw_state("gw");
                }
                prev_mqtt_ok = ns.mqtt_ok;
                break;
            }

            default:
                break;
            }
        }

        /* Heartbeat, config retry & online/offline supervision cho 4 Node */
        bool alarm_dirty = false;
        for (uint8_t i = 0; i < GW_NODE_COUNT; ++i) {
            const uint8_t node_id = (uint8_t)(i + 1U);
            const bool online = gateway_state_online(&nodes[i], cfg.limits[i].period_s, now);

            if (gateway_state_heartbeat_due(&nodes[i], cfg.limits[i].period_s, now)) {
                radio_control_t ctrl = {
                    .type = RADIO_CONTROL_HEARTBEAT,
                    .node_id = node_id,
                    .sequence = gateway_state_begin_heartbeat(&nodes[i], now),
                    .pre_delay_ms = 0U,
                };
                (void)xQueueSend(s_radio_controls, &ctrl, 0U);
            }
            if (nodes[i].provisioned && gateway_state_config_pending(&nodes[i], NULL)) {
                const uint32_t retry_ms = online ? CONFIG_RETRY_ONLINE_MS
                                                 : CONFIG_RETRY_OFFLINE_MS;
                if ((uint32_t)(now - nodes[i].last_config_send_ms) >= retry_ms) {
                    const uint8_t rflags = make_relay_ctrl_flags(&cfg.relay[i],
                                                                 relay_desired[i],
                                                                 relay_reset_trip[i]);
                    queue_lora_config(node_id, &nodes[i], &cfg.limits[i], rflags, 0U);
                    nodes[i].last_config_send_ms = now;
                }
            }

            if (online != nodes[i].previous_online) {
                char msg[40];
                ESP_LOGI(TAG, "Node %u is %s", (unsigned)node_id, online ? "ONLINE" : "OFFLINE");
                snprintf(msg, sizeof(msg), "Node %u %s", (unsigned)node_id, online ? "ONLINE" : "OFFLINE");
                (void)gw_hmi_send_dbg(msg);
                if (!online) {
                    (void)gw_hmi_send_off(node_id);
                }
                nodes[i].offline_announced = !online;
                nodes[i].previous_online = online;
                alarm_dirty = true;
            } else if (!online && !nodes[i].offline_announced &&
                       gateway_state_offline_due(&nodes[i], cfg.limits[i].period_s, now)) {
                char msg[40];
                ESP_LOGI(TAG, "Node %u is OFFLINE", (unsigned)node_id);
                snprintf(msg, sizeof(msg), "Node %u OFFLINE (boot timeout)", (unsigned)node_id);
                (void)gw_hmi_send_dbg(msg);
                (void)gw_hmi_send_off(node_id);
                nodes[i].offline_announced = true;
                alarm_dirty = true;
            }
        }
        if (alarm_dirty) {
            update_aggregate_alarm(nodes, cfg.limits, cfg.gw_buzzer_en, now);
        }

        /* Bo lap lich tu dong dong/cat Relay bang RTC noi (SNTP Wi-Fi / 4G BTS, GMT+7) */
        if ((uint32_t)(now - last_sched_check_ms) >= 1000U) {
            last_sched_check_ms = now;
            if (gw_net_get_unix_time(NULL)) {
                uint16_t sched_stagger = 0U;
                for (uint8_t i = 0; i < GW_NODE_COUNT; ++i) {
                    if (cfg.relay[i].mode != (uint8_t)GW_RELAY_AUTO) continue;
                    const bool next_des = eval_relay_desired(&cfg.relay[i], relay_desired[i]);
                    if (next_des != relay_desired[i]) {
                        const uint8_t nid = (uint8_t)(i + 1U);
                        relay_desired[i] = next_des;
                        if (!next_des) {
                            relay_tripped[i] = false;
                        }
                        ESP_LOGI(TAG, "RTC schedule -> Node %u Relay %s",
                                 (unsigned)nid, next_des ? "ON" : "OFF");
                        char d[56];
                        snprintf(d, sizeof(d), "Hen gio -> N%02u Den %s",
                                 (unsigned)nid, next_des ? "BAT" : "TAT");
                        (void)gw_hmi_send_dbg(d);
                        (void)gateway_state_queue_config(&nodes[i]);
                        if (nodes[i].provisioned) {
                            const uint8_t rflags = make_relay_ctrl_flags(&cfg.relay[i],
                                                                         relay_desired[i],
                                                                         relay_reset_trip[i]);
                            queue_lora_config(nid, &nodes[i], &cfg.limits[i], rflags, sched_stagger);
                            sched_stagger = BATCH_CONFIG_STAGGER_MS;
                            nodes[i].last_config_send_ms = now;
                        }
                        (void)gw_hmi_send_relay(nid, &cfg.relay[i], relay_actual[i], relay_tripped[i]);
                        gw_net_publish_config_state(nid, &cfg.limits[i], &cfg.relay[i],
                                                    relay_actual[i], relay_tripped[i], "gw", false);
                    }
                }
            }
        }

        /* Gui NET dinh ky moi 2.5s giu lien ket voi HMI (tranh timeout 10s) */
        if ((uint32_t)(now - last_net_tx_ms) >= GATEWAY_HMI_NET_PERIOD_MS) {
            push_net_to_hmi();
            last_net_tx_ms = now;
        }

        /* Dong bo gio RTC noi sang HMI ngay khi SNTP san sang va dinh ky moi 5 phut */
        if (gw_net_get_unix_time(NULL) &&
            (!time_pushed_once || (uint32_t)(now - last_time_tx_ms) >= HMI_TIME_RESYNC_MS)) {
            push_time_to_hmi(now, &last_time_tx_ms);
            time_pushed_once = true;
        }

        gateway_alarm_tick(now);
    }
}

/* =========================================================================
 * Gateway DHT11 Sensor Task (Core 1, Priority 2 - tach rieng khoi LoRa Core 0)
 * ========================================================================= */
static void gw_dht11_task(void *argument)
{
    (void)argument;
    (void)esp_task_wdt_add(NULL);

    /* Cho 1.5s on dinh nguon cam bien DHT11 (chia slice 250ms de reset WDT) */
    for (int i = 0; i < 6; ++i) {
        (void)esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(250U));
    }

    for (;;) {
        (void)esp_task_wdt_reset();
        int16_t t_x10 = 0;
        uint16_t h_pct = 0U;
        const bool ok = gw_dht11_read(&t_x10, &h_pct);

        app_event_t ev = {
            .type = APP_EV_GW_DHT,
            .dht_temp_x10 = t_x10,
            .dht_hum_pct = h_pct,
            .dht_ok = ok,
        };
        post_app_event(&ev);

        /* Ngu theo chu ky s_gw_dht_period_s (chia tung slice 250ms de phan hoi nhanh khi doi chu ky) */
        const uint32_t start_ms = now_ms();
        for (;;) {
            (void)esp_task_wdt_reset();
            uint16_t per_s = s_gw_dht_period_s;
            if (per_s < 2U) per_s = 2U;
            if (per_s > 60U) per_s = 60U;
            if ((uint32_t)(now_ms() - start_ms) >= (uint32_t)per_s * 1000U) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(250U));
        }
    }
}

/* Gui khung RGB(0,0,0) bang RMT phan cung (chinh xac 300ns/900ns) de tat han WS2812 */
static void rmt_send_ws2812_zero(gpio_num_t pin)
{
    rmt_channel_handle_t chan = NULL;
    rmt_encoder_handle_t enc = NULL;
    const rmt_tx_channel_config_t tx_cfg = {
        .gpio_num = pin,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10000000U, /* 10 MHz -> 1 tick = 100 ns */
        .mem_block_symbols = 64,
        .trans_queue_depth = 2,
    };
    if (rmt_new_tx_channel(&tx_cfg, &chan) != ESP_OK) {
        return;
    }
    const rmt_bytes_encoder_config_t enc_cfg = {
        .bit0 = { .level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9 }, /* 300ns H, 900ns L */
        .bit1 = { .level0 = 1, .duration0 = 7, .level1 = 0, .duration1 = 6 }, /* 700ns H, 600ns L */
        .flags = { .msb_first = 1 },
    };
    if (rmt_new_bytes_encoder(&enc_cfg, &enc) == ESP_OK && rmt_enable(chan) == ESP_OK) {
        const uint8_t zeros[12] = {0}; /* Du tat toi da 4 LED noi tiep */
        const rmt_transmit_config_t tcfg = {
            .loop_count = 0,
            .flags = { .eot_level = 0 },
        };
        for (int i = 0; i < 2; ++i) {
            if (rmt_transmit(chan, enc, zeros, sizeof(zeros), &tcfg) == ESP_OK) {
                (void)rmt_tx_wait_all_done(chan, 100);
            }
            esp_rom_delay_us(400);
        }
        (void)rmt_disable(chan);
    }
    if (enc != NULL) (void)rmt_del_encoder(enc);
    (void)rmt_del_channel(chan);

    const gpio_config_t io = {
        .pin_bit_mask = (1ULL << pin),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&io) == ESP_OK) {
        gpio_set_level(pin, 0);
    }
}

/* Tat han LED RGB WS2812 gan san tren bo ESP32-S3 (ho tro ca GPIO48 lan GPIO38) */
static void turn_off_onboard_rgb_led(void)
{
    rmt_send_ws2812_zero(GPIO_NUM_48);
    rmt_send_ws2812_zero(GPIO_NUM_38);
}

void app_main(void)
{
    static gw_nvs_config_t s_boot_cfg;

    turn_off_onboard_rgb_led();

    const esp_reset_reason_t rst = esp_reset_reason();
    if (rst == ESP_RST_TASK_WDT || rst == ESP_RST_INT_WDT || rst == ESP_RST_WDT) {
        ESP_LOGW(TAG, "Recovered from Watchdog reset (reason=%d)", (int)rst);
    }

    const esp_task_wdt_config_t twdt_cfg = {
        .timeout_ms = 30000U,
        .idle_core_mask = (1U << 0) | (1U << 1),
        .trigger_panic = true,
    };
    esp_err_t wdt_err = esp_task_wdt_reconfigure(&twdt_cfg);
    if (wdt_err == ESP_ERR_INVALID_STATE) {
        wdt_err = esp_task_wdt_init(&twdt_cfg);
    }
    if (wdt_err == ESP_OK) {
        ESP_LOGI(TAG, "Task Watchdog enabled (timeout=30s, panic=on, cores=0+1)");
    } else {
        ESP_LOGW(TAG, "Task Watchdog config failed: %s", esp_err_to_name(wdt_err));
    }

    ESP_ERROR_CHECK(gw_nvs_init());
    ESP_ERROR_CHECK(gw_nvs_load(&s_boot_cfg));
    s_gw_dht_period_s = s_boot_cfg.gw_env_lim.period_s;

    const esp_err_t alarm_error = gateway_alarm_init();
    if (alarm_error != ESP_OK) {
        ESP_LOGE(TAG, "LED/buzzer startup failed: %s", esp_err_to_name(alarm_error));
    }
    (void)gw_dht11_init();

    s_app_events = xQueueCreate(APP_QUEUE_LENGTH, sizeof(app_event_t));
    s_radio_controls = xQueueCreate(CONTROL_QUEUE_LENGTH, sizeof(radio_control_t));
    if (s_app_events == NULL || s_radio_controls == NULL) {
        ESP_LOGE(TAG, "Gateway queue allocation failed");
        return;
    }

    const gw_hmi_callbacks_t hmi_cb = {
        .on_sync = cb_hmi_sync,
        .on_set_limits = cb_hmi_set_limits,
        .on_set_relay = cb_hmi_set_relay,
        .on_set_gw_env = cb_hmi_set_gw_env,
        .on_set_net = cb_hmi_set_net,
        .on_set_wifi = cb_hmi_set_wifi,
        .on_wifi_scan = cb_hmi_wifi_scan,
        .on_alarm_clear = cb_hmi_alarm_clear,
    };
    const esp_err_t hmi_err = gw_hmi_uart_start(&hmi_cb);
    if (hmi_err != ESP_OK) {
        ESP_LOGE(TAG, "HMI UART2 startup failed: %s", esp_err_to_name(hmi_err));
    }

    const gw_net_callbacks_t net_cb = {
        .on_mqtt_config = cb_mqtt_config,
        .on_mqtt_relay = cb_mqtt_relay,
        .on_mqtt_gw_cmd = cb_mqtt_gw_cmd,
        .on_mqtt_gw_env_cfg = cb_mqtt_gw_env_cfg,
        .on_mqtt_alarm_clear = cb_mqtt_alarm_clear,
        .on_net_changed = cb_net_changed,
        .on_wifi_scan_done = cb_wifi_scan_done,
    };
    const esp_err_t net_err = gw_net_start(&s_boot_cfg, &net_cb);
    if (net_err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi/MQTT startup failed: %s", esp_err_to_name(net_err));
    }

    if (xTaskCreatePinnedToCore(gateway_radio_task, "gateway_radio", 4096U,
                                NULL, 5U, &s_radio_task, 0) != pdPASS ||
        xTaskCreatePinnedToCore(gateway_process_task, "gateway_process", 5120U,
                                &s_boot_cfg, 4U, NULL, 0) != pdPASS ||
        xTaskCreatePinnedToCore(gw_dht11_task, "gw_dht11", 3072U,
                                NULL, 2U, NULL, 1) != pdPASS) {
        ESP_LOGE(TAG, "Gateway task creation failed");
        return;
    }
    if (init_dio0_interrupt() != ESP_OK) {
        ESP_LOGW(TAG, "DIO0 interrupt unavailable; 20 ms radio fallback active");
    }
    ESP_LOGI(TAG, "ESP32-S3 LoRa Gateway started (4-Node + UART2 HMI + Wi-Fi/MQTT)");
}
