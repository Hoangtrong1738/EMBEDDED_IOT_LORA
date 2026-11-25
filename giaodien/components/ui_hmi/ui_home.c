#include "ui_hmi.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "bsp_lcd.h"
#include "esp_log.h"
#include "hmi_model.h"
#include "hmi_proto.h"

extern const lv_font_t ui_font_vn_12;
extern const lv_font_t ui_font_vn_14;
extern const lv_font_t ui_font_vn_16;
extern const lv_font_t ui_font_vn_20;
extern lv_color_t ui_theme_bg(void);
extern lv_color_t ui_theme_text(void);
extern lv_color_t ui_node_color(hmi_node_state_t state);

static const char *TAG = "ui_hmi";

static lv_obj_t *s_home;
static lv_obj_t *s_detail;
static lv_obj_t *s_node_set;
static lv_obj_t *s_net_set;
static lv_obj_t *s_home_top;
static lv_obj_t *s_home_bottom;
static lv_obj_t *s_home_cards[HMI_NODE_COUNT];
static lv_obj_t *s_home_labels[HMI_NODE_COUNT][3];
static lv_obj_t *s_home_metric_right[HMI_NODE_COUNT][2];
static lv_obj_t *s_home_dots[HMI_NODE_COUNT];
static lv_obj_t *s_home_node_status[HMI_NODE_COUNT];
static lv_obj_t *s_home_rssi[HMI_NODE_COUNT];
static lv_obj_t *s_home_status;
static lv_obj_t *s_detail_top;
static lv_obj_t *s_node_top;
static lv_obj_t *s_net_top;
static lv_obj_t *s_detail_title;
static lv_obj_t *s_home_list;
static lv_obj_t *s_detail_cards[6];
static lv_obj_t *s_detail_values[6];
static lv_obj_t *s_detail_diag;
static lv_obj_t *s_detail_alert;
static lv_obj_t *s_node_title;
static lv_obj_t *s_node_rows[6];
static lv_obj_t *s_node_names[6];
static lv_obj_t *s_node_values[6];
static lv_obj_t *s_node_enable_labels[5];
static lv_obj_t *s_buzzer_node_label;
static lv_obj_t *s_buzzer_gw_label;
static lv_obj_t *s_net_status;
static lv_obj_t *s_net_mode_buttons[4];
static lv_obj_t *s_net_mqtt_button;
static lv_obj_t *s_net_demo_button;
static lv_obj_t *s_wifi_panel;
static lv_obj_t *s_wifi_ssid;
static lv_obj_t *s_wifi_password;
static lv_obj_t *s_wifi_keyboard;
static uint8_t s_active_node;
static bool s_last_theme_dark;

static void detail_build(void);
static void node_set_build(void);
static void net_set_build(void);
static void home_refresh(void);
static void detail_refresh(void);
static void node_set_refresh(void);
static void net_set_refresh(void);

static void set_label_color(lv_obj_t *obj, lv_color_t color)
{
    lv_obj_set_style_text_color(obj, color, LV_PART_MAIN);
}

static void apply_theme(void)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    if (model.dark_theme == s_last_theme_dark) {
        return;
    }

    s_last_theme_dark = model.dark_theme;
    const lv_color_t bg = model.dark_theme ? lv_color_hex(0x071423) : lv_color_hex(0xDCE7F1);
    const lv_color_t card = model.dark_theme ? lv_color_hex(0x102A43) : lv_color_hex(0xFFFFFF);
    const lv_color_t gateway = lv_color_hex(0x00E676);
    const lv_color_t metric = lv_color_hex(0xFFD700);
    const lv_color_t text = model.dark_theme ? lv_color_hex(0xF5FAFF) : lv_color_hex(0x10243A);

    lv_obj_t *screens[] = {s_home, s_detail, s_node_set, s_net_set};
    for (size_t i = 0; i < sizeof(screens) / sizeof(screens[0]); ++i) {
        lv_obj_set_style_bg_color(screens[i], bg, LV_PART_MAIN);
        lv_obj_set_style_text_color(screens[i], text, LV_PART_MAIN);
    }

    lv_obj_set_style_bg_color(s_home_top, gateway, LV_PART_MAIN);
    lv_obj_t *containers[] = {s_detail_top, s_node_top, s_net_top};
    for (size_t i = 0; i < sizeof(containers) / sizeof(containers[0]); ++i) {
        if (containers[i] != NULL && containers[i] != s_net_status) {
            lv_obj_set_style_bg_color(containers[i], card, LV_PART_MAIN);
        }
    }

    for (uint32_t i = 0; i < HMI_NODE_COUNT; ++i) {
        lv_obj_set_style_bg_color(s_home_cards[i], card, LV_PART_MAIN);
        set_label_color(s_home_labels[i][0], text);
        set_label_color(s_home_labels[i][1], metric);
        set_label_color(s_home_labels[i][2], metric);
        for (uint32_t j = 0; j < 2; ++j) set_label_color(s_home_metric_right[i][j], metric);
        set_label_color(s_home_node_status[i], text);
        set_label_color(s_home_rssi[i], text);
    }
    for (uint32_t i = 0; i < 6; ++i) {
        lv_obj_set_style_bg_color(s_detail_cards[i], card, LV_PART_MAIN);
        set_label_color(s_detail_values[i], text);
        lv_obj_set_style_bg_color(s_node_rows[i], card, LV_PART_MAIN);
        set_label_color(s_node_names[i], text);
        set_label_color(s_node_values[i], text);
    }
    for (uint32_t i = 0; i < 5; ++i) set_label_color(s_node_enable_labels[i], text);
    set_label_color(s_home_status, lv_color_hex(0x071423));
    set_label_color(s_detail_title, text);
    set_label_color(s_detail_diag, text);
    set_label_color(s_node_title, text);
    set_label_color(s_net_status, text);
}

static void report_send_error(const char *command, esp_err_t err)
{
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to send %s: %s", command, esp_err_to_name(err));
    }
}

static lv_obj_t *make_button(lv_obj_t *parent, const char *text, int32_t x, int32_t y,
                             int32_t width, int32_t height)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, width, height);
    lv_obj_set_style_radius(button, 5, LV_PART_MAIN);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x0877FF), LV_PART_MAIN);

    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, &ui_font_vn_12, LV_PART_MAIN);
    set_label_color(label, lv_color_white());
    lv_obj_center(label);
    return button;
}

static void style_screen(lv_obj_t *screen)
{
    lv_obj_set_style_bg_color(screen, ui_theme_bg(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_pad_all(screen, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(screen, &ui_font_vn_14, LV_PART_MAIN);
    set_label_color(screen, ui_theme_text());
}

static void open_home_cb(lv_event_t *event)
{
    (void)event;
    lv_screen_load_anim(s_home, LV_SCR_LOAD_ANIM_MOVE_RIGHT, 120, 0, false);
}

static void open_detail_cb(lv_event_t *event)
{
    s_active_node = (uint8_t)(intptr_t)lv_event_get_user_data(event);
    detail_refresh();
    lv_screen_load_anim(s_detail, LV_SCR_LOAD_ANIM_MOVE_LEFT, 120, 0, false);
}

static void open_node_set_cb(lv_event_t *event)
{
    (void)event;
    node_set_refresh();
    lv_screen_load_anim(s_node_set, LV_SCR_LOAD_ANIM_MOVE_LEFT, 120, 0, false);
}

static void open_net_set_cb(lv_event_t *event)
{
    (void)event;
    net_set_refresh();
    lv_screen_load_anim(s_net_set, LV_SCR_LOAD_ANIM_MOVE_LEFT, 120, 0, false);
}

static void home_refresh(void)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);

    char status[48];
    snprintf(status, sizeof(status), "%s | MQTT %s",
             model.net.state == HMI_NET_GW_LOST ? "MAT GATEWAY" : hmi_net_state_label(model.net.state),
             model.net.mqtt_ok ? "OK" : "--");
    lv_label_set_text(s_home_status, status);

    uint32_t online = 0U;
    bool any_alarm = false;
    for (uint32_t i = 0; i < HMI_NODE_COUNT; ++i) {
        const hmi_node_t *node = &model.nodes[i];
        const bool connected = node->state == HMI_NODE_ONLINE ||
                               node->state == HMI_NODE_WARNING ||
                               node->state == HMI_NODE_ALARM ||
                               node->state == HMI_NODE_SENSOR_ERR;
        const lv_color_t connection_color = connected ? lv_color_hex(0x00C853) :
                                                        lv_color_hex(0xFF0000);
        if (connected) {
            online++;
        }
        any_alarm = any_alarm || (node->state == HMI_NODE_ALARM);

        char title[40];
        snprintf(title, sizeof(title), "NODE %02lu", (unsigned long)(i + 1U));
        lv_label_set_text(s_home_labels[i][0], title);
        lv_label_set_text(s_home_node_status[i], connected ? "ONLINE" : "OFFLINE");
        set_label_color(s_home_node_status[i], connection_color);
        lv_obj_set_style_bg_color(s_home_dots[i], connection_color, LV_PART_MAIN);

        char rssi[16];
        if (node->has_rf) {
            snprintf(rssi, sizeof(rssi), "%d dBm", (int)node->rssi);
        } else {
            snprintf(rssi, sizeof(rssi), "-- dBm");
        }
        lv_label_set_text(s_home_rssi[i], rssi);

        char voltage[24];
        char current[24];
        if (node->has_data) {
            snprintf(voltage, sizeof(voltage), "%.1f V", node->voltage_x10 / 10.0f);
            snprintf(current, sizeof(current), "%.2f A", node->current_ma / 1000.0f);
        } else {
            snprintf(voltage, sizeof(voltage), "--.- V");
            snprintf(current, sizeof(current), "-.-- A");
        }
        lv_label_set_text(s_home_labels[i][1], voltage);
        lv_label_set_text(s_home_metric_right[i][0], current);

        char power[24];
        char temperature[24];
        if (node->has_data) {
            snprintf(power, sizeof(power), "%.0f W", node->power_mw / 1000.0f);
            snprintf(temperature, sizeof(temperature), "%.1f C", node->temp_x10 / 10.0f);
        } else {
            snprintf(power, sizeof(power), "--- W");
            snprintf(temperature, sizeof(temperature), "--.- C");
        }
        lv_label_set_text(s_home_labels[i][2], power);
        lv_label_set_text(s_home_metric_right[i][1], temperature);
    }

    char footer[40];
    snprintf(footer, sizeof(footer), "%lu/4 NODE ONLINE | %s",
             (unsigned long)online, any_alarm ? "CANH BAO" : "AN TOAN");
    lv_label_set_text(s_home_bottom, footer);
    lv_obj_set_style_text_color(s_home_bottom,
                                any_alarm ? lv_color_hex(0xFF4258) : ui_theme_text(),
                                LV_PART_MAIN);
}

static void detail_refresh(void)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const hmi_node_t *node = &model.nodes[s_active_node];

    char title[40];
    snprintf(title, sizeof(title), "NODE %02u", s_active_node + 1U);
    lv_label_set_text(s_detail_title, title);
    lv_obj_set_style_text_color(s_detail_title, ui_node_color(node->state), LV_PART_MAIN);

    char values[6][32];
    if (node->has_data) {
        snprintf(values[0], sizeof(values[0]), "%.1f V", node->voltage_x10 / 10.0f);
        snprintf(values[1], sizeof(values[1]), "%.2f A", node->current_ma / 1000.0f);
        snprintf(values[2], sizeof(values[2]), "%.0f W", node->power_mw / 1000.0f);
        snprintf(values[3], sizeof(values[3]), "%.2f kWh", node->energy_wh / 1000.0f);
        snprintf(values[4], sizeof(values[4]), "%.1f C", node->temp_x10 / 10.0f);
        snprintf(values[5], sizeof(values[5]), "%u %%", (unsigned)node->hum_pct);
    } else {
        for (uint32_t i = 0; i < 6; ++i) snprintf(values[i], sizeof(values[i]), "--");
    }
    for (uint32_t i = 0; i < 6; ++i) lv_label_set_text(s_detail_values[i], values[i]);

    char diag[96];
    snprintf(diag, sizeof(diag), "Trang thai: %s | RSSI: %d dBm",
             hmi_node_state_label(node->state), node->has_rf ? (int)node->rssi : 0);
    lv_label_set_text(s_detail_diag, diag);

    const char *alert = node->alarm_mask ? "VUOT NGUONG - CANH BAO" :
                        node->warn_mask ? "GAN NGUONG - CAN THEO DOI" :
                        node->state == HMI_NODE_SENSOR_ERR ? "LOI CAM BIEN" :
                        node->state == HMI_NODE_OFFLINE ? "NODE MAT KET NOI" :
                        "THONG SO TRONG NGUONG";
    lv_label_set_text(s_detail_alert, alert);
    lv_obj_set_style_bg_color(s_detail_alert,
                              node->alarm_mask ? lv_color_hex(0xD50032) :
                              node->warn_mask ? lv_color_hex(0xE87500) :
                              node->state == HMI_NODE_SENSOR_ERR ? lv_color_hex(0x8E24AA) :
                              node->state == HMI_NODE_OFFLINE ? lv_color_hex(0x455A64) :
                              node->state == HMI_NODE_WAIT ? lv_color_hex(0x0277BD) :
                              lv_color_hex(0x008F45), LV_PART_MAIN);
}

static void node_set_refresh(void)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const hmi_node_limits_t *limits = &model.nodes[s_active_node].limits;

    char title[32];
    snprintf(title, sizeof(title), "NGUONG %02u", s_active_node + 1U);
    lv_label_set_text(s_node_title, title);

    char values[6][24];
    snprintf(values[0], sizeof(values[0]), "%u s", limits->period_s);
    snprintf(values[1], sizeof(values[1]), "%u V", limits->volt_max);
    snprintf(values[2], sizeof(values[2]), "%.1f A", limits->amp_max_x10 / 10.0f);
    snprintf(values[3], sizeof(values[3]), "%u W", limits->watt_max);
    snprintf(values[4], sizeof(values[4]), "%u C", limits->temp_max);
    snprintf(values[5], sizeof(values[5]), "%u %%", limits->hum_max);
    for (uint32_t i = 0; i < 6; ++i) lv_label_set_text(s_node_values[i], values[i]);
    for (uint32_t i = 0; i < 5; ++i) {
        const bool enabled = (limits->en_mask & (1U << i)) != 0U;
        lv_label_set_text(s_node_enable_labels[i], enabled ? "BAT" : "TAT");
        lv_obj_set_style_bg_color(lv_obj_get_parent(s_node_enable_labels[i]),
                                  enabled ? lv_color_hex(0x00A843) :
                                  lv_color_hex(0x52677A), LV_PART_MAIN);
    }
    lv_label_set_text(s_buzzer_node_label, limits->buzzer_node ? "COI NODE: BAT" : "COI NODE: TAT");
    lv_label_set_text(s_buzzer_gw_label, limits->buzzer_gw ? "COI GW: BAT" : "COI GW: TAT");
    lv_obj_set_style_bg_color(lv_obj_get_parent(s_buzzer_node_label),
                              limits->buzzer_node ? lv_color_hex(0x00A843) :
                              lv_color_hex(0x52677A), LV_PART_MAIN);
    lv_obj_set_style_bg_color(lv_obj_get_parent(s_buzzer_gw_label),
                              limits->buzzer_gw ? lv_color_hex(0x00A843) :
                              lv_color_hex(0x52677A), LV_PART_MAIN);
}

static void net_set_refresh(void)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    char status[80];
    snprintf(status, sizeof(status), "Wi-Fi %s %d dBm | 4G %s %u",
             model.net.wifi_ok ? "OK" : "--", model.net.wifi_rssi,
             model.net.g4_ok ? "OK" : "--", model.net.g4_csq);
    lv_label_set_text(s_net_status, status);
    const hmi_net_mode_t modes[] = {HMI_NET_MODE_WIFI, HMI_NET_MODE_4G,
                                    HMI_NET_MODE_AUTO, HMI_NET_MODE_OFF};
    for (uint32_t i = 0; i < 4; ++i) {
        lv_obj_set_style_bg_color(s_net_mode_buttons[i],
                                  model.net.mode == modes[i] ? lv_color_hex(0x00A843) :
                                  lv_color_hex(0x0877FF), LV_PART_MAIN);
    }
    lv_obj_set_style_bg_color(s_net_mqtt_button,
                              model.net.mqtt_en ? lv_color_hex(0x00A843) :
                              lv_color_hex(0x52677A), LV_PART_MAIN);
    lv_label_set_text(lv_obj_get_child(s_net_mqtt_button, 0),
                      model.net.mqtt_en ? "MQTT BAT" : "MQTT TAT");
    lv_label_set_text(lv_obj_get_child(s_net_demo_button, 0),
                      model.demo_mode ? "DEMO BAT" : "DEMO TAT");
    lv_obj_set_style_bg_color(s_net_demo_button,
                              model.demo_mode ? lv_color_hex(0x00A843) :
                              lv_color_hex(0x52677A), LV_PART_MAIN);
}

static void ui_refresh_cb(lv_timer_t *timer)
{
    (void)timer;
    apply_theme();
    lv_obj_t *active = lv_screen_active();
    if (active == s_home) home_refresh();
    else if (active == s_detail) detail_refresh();
    else if (active == s_node_set) node_set_refresh();
    else if (active == s_net_set) net_set_refresh();
}

static void theme_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    hmi_model_set_dark_theme(!model.dark_theme);
    apply_theme();
}

static void send_net_command(hmi_net_mode_t mode, bool mqtt, bool buzzer,
                             hmi_net_action_t action)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    if (!model.demo_mode) {
        esp_err_t err = hmi_proto_send_netset(mode, mqtt, buzzer, action);
        if (err != ESP_OK) {
            report_send_error("NETSET", err);
            return;
        }
    }
    hmi_model_set_local_net(mode, mqtt, buzzer, action, lv_tick_get());
}

static void mute_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    send_net_command(model.net.mode, model.net.mqtt_en, false,
                     HMI_NET_ACTION_MUTE_BUZZER);
}

static void open_wifi_panel_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    lv_textarea_set_text(s_wifi_ssid, strcmp(model.net.ssid, "--") == 0 ? "" : model.net.ssid);
    lv_textarea_set_text(s_wifi_password, "");
    lv_obj_clear_flag(s_wifi_panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_wifi_panel);
    lv_keyboard_set_textarea(s_wifi_keyboard, s_wifi_ssid);
}

static void close_wifi_panel_cb(lv_event_t *event)
{
    (void)event;
    lv_obj_add_flag(s_wifi_panel, LV_OBJ_FLAG_HIDDEN);
}

static void wifi_textarea_focus_cb(lv_event_t *event)
{
    lv_obj_t *textarea = lv_event_get_target(event);
    lv_keyboard_set_textarea(s_wifi_keyboard, textarea);
}

static void wifi_save_cb(lv_event_t *event)
{
    (void)event;
    const char *ssid = lv_textarea_get_text(s_wifi_ssid);
    const char *password = lv_textarea_get_text(s_wifi_password);
    if (ssid == NULL || ssid[0] == '\0') {
        ESP_LOGW(TAG, "Wi-Fi SSID is required");
        return;
    }

    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    if (!model.demo_mode) {
        esp_err_t err = hmi_proto_send_wifiset(ssid, password);
        if (err != ESP_OK) {
            report_send_error("WIFISET", err);
            return;
        }
    }
    hmi_model_set_local_wifi_ssid(ssid);
    lv_obj_add_flag(s_wifi_panel, LV_OBJ_FLAG_HIDDEN);
}

static void net_mode_cb(lv_event_t *event)
{
    const hmi_net_mode_t mode = (hmi_net_mode_t)(intptr_t)lv_event_get_user_data(event);
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    send_net_command(mode, model.net.mqtt_en, model.net.gw_buzzer_en,
                     HMI_NET_ACTION_APPLY);
}

static void mqtt_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    send_net_command(model.net.mode, !model.net.mqtt_en, model.net.gw_buzzer_en,
                     HMI_NET_ACTION_APPLY);
}

static void reconnect_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    send_net_command(model.net.mode, model.net.mqtt_en, model.net.gw_buzzer_en,
                     HMI_NET_ACTION_RECONNECT_WIFI);
}

static void demo_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    hmi_model_set_demo_mode(!model.demo_mode, lv_tick_get());
}

static void brightness_cb(lv_event_t *event)
{
    const uint8_t percent = (uint8_t)(intptr_t)lv_event_get_user_data(event);
    bsp_lcd_set_brightness(percent);
    hmi_model_set_brightness(percent);
}

static void node_step_cb(lv_event_t *event)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    hmi_node_limits_t limits = model.nodes[s_active_node].limits;
    const intptr_t value = (intptr_t)lv_event_get_user_data(event);
    switch ((int32_t)value) {
    case -1001: limits.period_s = limits.period_s > 1U ? limits.period_s - 1U : 1U; break;
    case 1001: limits.period_s = limits.period_s < 3600U ? limits.period_s + 1U : 3600U; break;
    case -250: limits.volt_max = limits.volt_max > 200U ? limits.volt_max - 5U : 200U; break;
    case 250: limits.volt_max = limits.volt_max < 300U ? limits.volt_max + 5U : 300U; break;
    case -10: limits.amp_max_x10 = limits.amp_max_x10 > 5U ? limits.amp_max_x10 - 5U : 5U; break;
    case 10: limits.amp_max_x10 = limits.amp_max_x10 < 300U ? limits.amp_max_x10 + 5U : 300U; break;
    case -50: limits.watt_max = limits.watt_max > 100U ? limits.watt_max - 50U : 100U; break;
    case 50: limits.watt_max = limits.watt_max < 6000U ? limits.watt_max + 50U : 6000U; break;
    case -1: limits.temp_max = limits.temp_max > 20U ? limits.temp_max - 1U : 20U; break;
    case 1: limits.temp_max = limits.temp_max < 100U ? limits.temp_max + 1U : 100U; break;
    case -85: limits.hum_max = limits.hum_max > 30U ? limits.hum_max - 5U : 30U; break;
    case 85: limits.hum_max = limits.hum_max < 100U ? limits.hum_max + 5U : 100U; break;
    default: break;
    }
    hmi_model_set_local_limits(s_active_node + 1U, &limits, lv_tick_get());
    node_set_refresh();
}

static void node_enable_cb(lv_event_t *event)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    hmi_node_limits_t limits = model.nodes[s_active_node].limits;
    const uint8_t mask = (uint8_t)(intptr_t)lv_event_get_user_data(event);
    limits.en_mask ^= mask;
    hmi_model_set_local_limits(s_active_node + 1U, &limits, lv_tick_get());
    node_set_refresh();
}

static void node_buzzer_cb(lv_event_t *event)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    hmi_node_limits_t limits = model.nodes[s_active_node].limits;
    if ((intptr_t)lv_event_get_user_data(event) == 0) {
        limits.buzzer_node = !limits.buzzer_node;
    } else {
        limits.buzzer_gw = !limits.buzzer_gw;
    }
    hmi_model_set_local_limits(s_active_node + 1U, &limits, lv_tick_get());
    node_set_refresh();
}

static void node_save_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const hmi_node_limits_t *limits = &model.nodes[s_active_node].limits;
    if (!model.demo_mode) {
        report_send_error("SET", hmi_proto_send_set(s_active_node + 1U, limits));
    }
}

static void node_restore_cb(lv_event_t *event)
{
    (void)event;
    hmi_node_limits_t limits;
    hmi_limits_defaults(&limits);
    hmi_model_set_local_limits(s_active_node + 1U, &limits, lv_tick_get());
    node_set_refresh();
}

static void node_prev_cb(lv_event_t *event)
{
    (void)event;
    s_active_node = (s_active_node + HMI_NODE_COUNT - 1U) % HMI_NODE_COUNT;
    node_set_refresh();
}

static void node_next_cb(lv_event_t *event)
{
    (void)event;
    s_active_node = (s_active_node + 1U) % HMI_NODE_COUNT;
    node_set_refresh();
}

static lv_obj_t *make_card(lv_obj_t *parent, int32_t x, int32_t y, int32_t width, int32_t height)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_size(card, width, height);
    lv_obj_set_style_radius(card, 6, LV_PART_MAIN);
    lv_obj_set_style_pad_all(card, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x102A43), LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, lv_color_hex(0x2D5977), LV_PART_MAIN);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    return card;
}

static lv_obj_t *make_home_node_button(lv_obj_t *parent, int32_t y)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_pos(button, 0, y);
    lv_obj_set_size(button, 312, 130);
    lv_obj_set_style_radius(button, 6, LV_PART_MAIN);
    lv_obj_set_style_pad_all(button, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x102A43), LV_PART_MAIN);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x1B4663),
                              LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_border_width(button, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(button, lv_color_hex(0x2D5977), LV_PART_MAIN);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    return button;
}

static void build_home(void)
{
    s_home = lv_screen_active();
    style_screen(s_home);

    s_home_top = make_card(s_home, 4, 2, 312, 34);
    lv_obj_set_style_border_width(s_home_top, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_home_top, lv_color_hex(0x00E676), LV_PART_MAIN);
    s_home_status = lv_label_create(s_home_top);
    lv_obj_set_pos(s_home_status, 6, 9);
    lv_obj_set_width(s_home_status, 202);
    lv_obj_set_style_text_font(s_home_status, &ui_font_vn_16, LV_PART_MAIN);
    set_label_color(s_home_status, lv_color_hex(0x071423));
    lv_obj_t *theme = make_button(s_home_top, "S/T", 218, 4, 42, 26);
    lv_obj_add_event_cb(theme, theme_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *mute = make_button(s_home_top, "MUTE", 266, 4, 42, 26);
    lv_obj_set_style_bg_color(mute, lv_color_hex(0xF0123D), LV_PART_MAIN);
    lv_obj_add_event_cb(mute, mute_cb, LV_EVENT_CLICKED, NULL);

    s_home_list = lv_obj_create(s_home);
    lv_obj_set_pos(s_home_list, 4, 40);
    lv_obj_set_size(s_home_list, 312, 168);
    lv_obj_set_style_bg_opa(s_home_list, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_home_list, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_home_list, 0, LV_PART_MAIN);
    lv_obj_add_flag(s_home_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(s_home_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_home_list, LV_SCROLLBAR_MODE_ON);
    lv_obj_set_style_bg_color(s_home_list, lv_color_hex(0x46647C), LV_PART_SCROLLBAR);
    lv_obj_set_style_width(s_home_list, 4, LV_PART_SCROLLBAR);

    for (uint32_t i = 0; i < HMI_NODE_COUNT; ++i) {
        const int32_t y = (int32_t)i * 138;
        s_home_cards[i] = make_home_node_button(s_home_list, y);
        s_home_dots[i] = lv_obj_create(s_home_cards[i]);
        lv_obj_set_pos(s_home_dots[i], 183, 7);
        lv_obj_set_size(s_home_dots[i], 14, 14);
        lv_obj_set_style_radius(s_home_dots[i], 7, LV_PART_MAIN);
        lv_obj_set_style_border_width(s_home_dots[i], 0, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(s_home_dots[i], LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_add_flag(s_home_dots[i], LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_clear_flag(s_home_dots[i], LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        s_home_node_status[i] = lv_label_create(s_home_cards[i]);
        lv_obj_set_pos(s_home_node_status[i], 205, 1);
        lv_obj_set_width(s_home_node_status[i], 100);
        lv_obj_set_style_text_font(s_home_node_status[i], &ui_font_vn_20, LV_PART_MAIN);
        set_label_color(s_home_node_status[i], lv_color_white());
        lv_obj_add_flag(s_home_node_status[i], LV_OBJ_FLAG_EVENT_BUBBLE);
        s_home_rssi[i] = lv_label_create(s_home_cards[i]);
        lv_obj_set_pos(s_home_rssi[i], 102, 5);
        lv_obj_set_width(s_home_rssi[i], 78);
        lv_obj_set_style_text_font(s_home_rssi[i], &ui_font_vn_14, LV_PART_MAIN);
        set_label_color(s_home_rssi[i], lv_color_white());
        lv_obj_add_flag(s_home_rssi[i], LV_OBJ_FLAG_EVENT_BUBBLE);

        for (uint32_t row = 0; row < 3; ++row) {
            s_home_labels[i][row] = lv_label_create(s_home_cards[i]);
            const int32_t y = row == 0 ? 1 : row == 1 ? 30 : 62;
            const int32_t width = row == 0 ? 90 : 144;
            lv_obj_set_pos(s_home_labels[i][row], 8, y);
            lv_obj_set_width(s_home_labels[i][row], width);
            const lv_font_t *font = row == 0 ? &ui_font_vn_20 : &lv_font_montserrat_24;
            lv_obj_set_style_text_font(s_home_labels[i][row], font, LV_PART_MAIN);
            set_label_color(s_home_labels[i][row],
                            row == 0 ? lv_color_white() : lv_color_hex(0xFFD700));
            lv_obj_add_flag(s_home_labels[i][row], LV_OBJ_FLAG_EVENT_BUBBLE);
        }

        for (uint32_t row = 0; row < 2; ++row) {
            s_home_metric_right[i][row] = lv_label_create(s_home_cards[i]);
            lv_obj_set_pos(s_home_metric_right[i][row], 160, row == 0 ? 30 : 62);
            lv_obj_set_width(s_home_metric_right[i][row], 144);
            lv_obj_set_style_text_font(s_home_metric_right[i][row],
                                       &lv_font_montserrat_24, LV_PART_MAIN);
            set_label_color(s_home_metric_right[i][row], lv_color_hex(0xFFD700));
            lv_obj_add_flag(s_home_metric_right[i][row], LV_OBJ_FLAG_EVENT_BUBBLE);
        }

        lv_obj_add_event_cb(s_home_cards[i], open_detail_cb, LV_EVENT_CLICKED,
                            (void *)(intptr_t)i);
    }

    s_home_bottom = lv_label_create(s_home);
    lv_obj_set_pos(s_home_bottom, 8, 216);
    lv_obj_set_width(s_home_bottom, 226);
    lv_obj_set_style_text_font(s_home_bottom, &ui_font_vn_14, LV_PART_MAIN);
    set_label_color(s_home_bottom, lv_color_white());
    lv_obj_t *network = make_button(s_home, "CAI DAT", 244, 210, 72, 28);
    lv_obj_add_event_cb(network, open_net_set_cb, LV_EVENT_CLICKED, NULL);
}

static void detail_build(void)
{
    s_detail = lv_obj_create(NULL);
    style_screen(s_detail);
    s_detail_top = make_card(s_detail, 4, 2, 312, 34);
    lv_obj_set_style_border_width(s_detail_top, 0, LV_PART_MAIN);
    lv_obj_t *back = make_button(s_detail_top, "<", 3, 4, 30, 26);
    lv_obj_add_event_cb(back, open_home_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *prev = make_button(s_detail_top, "-", 36, 4, 28, 26);
    lv_obj_add_event_cb(prev, node_prev_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *next = make_button(s_detail_top, "+", 67, 4, 28, 26);
    lv_obj_add_event_cb(next, node_next_cb, LV_EVENT_CLICKED, NULL);
    s_detail_title = lv_label_create(s_detail_top);
    lv_obj_set_pos(s_detail_title, 106, 8);
    lv_obj_set_width(s_detail_title, 148);
    lv_obj_set_style_text_font(s_detail_title, &ui_font_vn_14, LV_PART_MAIN);
    lv_obj_t *thresholds = make_button(s_detail_top, "SET", 264, 4, 44, 26);
    lv_obj_add_event_cb(thresholds, open_node_set_cb, LV_EVENT_CLICKED, NULL);

    const char *captions[6] = {"DIEN AP", "DONG DIEN", "CONG SUAT",
                               "DIEN NANG", "NHIET DO", "DO AM"};
    for (uint32_t i = 0; i < 6; ++i) {
        const int32_t x = 4 + (int32_t)(i % 2U) * 158;
        const int32_t y = 40 + (int32_t)(i / 2U) * 48;
        s_detail_cards[i] = make_card(s_detail, x, y, 152, 46);
        lv_obj_t *caption = lv_label_create(s_detail_cards[i]);
        lv_label_set_text(caption, captions[i]);
        lv_obj_set_pos(caption, 5, 2);
        lv_obj_set_style_text_font(caption, &ui_font_vn_12, LV_PART_MAIN);
        set_label_color(caption, lv_color_hex(0xB7D0E0));
        s_detail_values[i] = lv_label_create(s_detail_cards[i]);
        lv_obj_set_pos(s_detail_values[i], 5, 18);
        lv_obj_set_width(s_detail_values[i], 142);
        lv_obj_set_style_text_font(s_detail_values[i], &ui_font_vn_20, LV_PART_MAIN);
        set_label_color(s_detail_values[i], lv_color_white());
    }

    s_detail_diag = lv_label_create(s_detail);
    lv_obj_set_pos(s_detail_diag, 7, 184);
    lv_obj_set_width(s_detail_diag, 306);
    lv_obj_set_style_text_font(s_detail_diag, &ui_font_vn_14, LV_PART_MAIN);
    s_detail_alert = lv_label_create(s_detail);
    lv_obj_set_pos(s_detail_alert, 4, 205);
    lv_obj_set_size(s_detail_alert, 312, 31);
    lv_obj_set_style_radius(s_detail_alert, 5, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_detail_alert, 4, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_detail_alert, &ui_font_vn_14, LV_PART_MAIN);
    set_label_color(s_detail_alert, lv_color_white());
}

static lv_obj_t *make_setting_row(uint32_t index, const char *name, const char *value,
                                  int32_t x, int32_t y, lv_obj_t **value_label)
{
    lv_obj_t *row = make_card(s_node_set, x, y, 152, 44);
    s_node_names[index] = lv_label_create(row);
    lv_label_set_text(s_node_names[index], name);
    lv_obj_set_pos(s_node_names[index], 4, 3);
    lv_obj_set_width(s_node_names[index], 68);
    lv_obj_set_style_text_font(s_node_names[index], &ui_font_vn_14, LV_PART_MAIN);
    set_label_color(s_node_names[index], lv_color_white());
    *value_label = lv_label_create(row);
    lv_label_set_text(*value_label, value);
    lv_obj_set_pos(*value_label, 4, 23);
    lv_obj_set_width(*value_label, 68);
    lv_obj_set_style_text_font(*value_label, &ui_font_vn_14, LV_PART_MAIN);
    set_label_color(*value_label, lv_color_hex(0xB7D0E0));
    return row;
}

static void node_set_build(void)
{
    s_node_set = lv_obj_create(NULL);
    style_screen(s_node_set);
    s_node_top = make_card(s_node_set, 4, 2, 312, 34);
    lv_obj_set_style_border_width(s_node_top, 0, LV_PART_MAIN);
    lv_obj_t *back = make_button(s_node_top, "<", 3, 4, 30, 26);
    lv_obj_add_event_cb(back, open_home_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *prev = make_button(s_node_top, "-", 36, 4, 28, 26);
    lv_obj_add_event_cb(prev, node_prev_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *next = make_button(s_node_top, "+", 67, 4, 28, 26);
    lv_obj_add_event_cb(next, node_next_cb, LV_EVENT_CLICKED, NULL);
    s_node_title = lv_label_create(s_node_top);
    lv_obj_set_pos(s_node_title, 105, 8);
    lv_obj_set_width(s_node_title, 94);
    lv_obj_set_style_text_font(s_node_title, &ui_font_vn_14, LV_PART_MAIN);
    lv_obj_t *restore = make_button(s_node_top, "RST", 204, 4, 52, 26);
    lv_obj_add_event_cb(restore, node_restore_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *save = make_button(s_node_top, "LUU", 262, 4, 46, 26);
    lv_obj_add_event_cb(save, node_save_cb, LV_EVENT_CLICKED, NULL);

    const char *names[6] = {"Chu ky", "Dien ap", "Dong dien",
                            "Cong suat", "Nhiet do", "Do am"};
    const intptr_t minus[6] = {-1001, -250, -10, -50, -1, -85};
    const intptr_t plus[6] = {1001, 250, 10, 50, 1, 85};
    for (uint32_t i = 0; i < 6; ++i) {
        const int32_t x = 4 + (int32_t)(i % 2U) * 158;
        const int32_t y = 41 + (int32_t)(i / 2U) * 48;
        s_node_rows[i] = make_setting_row(i, names[i], "--", x, y,
                                          &s_node_values[i]);
        lv_obj_t *decrease = make_button(s_node_rows[i], "-", 76, 9, 20, 26);
        lv_obj_add_event_cb(decrease, node_step_cb, LV_EVENT_CLICKED, (void *)minus[i]);
        lv_obj_t *increase = make_button(s_node_rows[i], "+", 98, 9, 20, 26);
        lv_obj_add_event_cb(increase, node_step_cb, LV_EVENT_CLICKED, (void *)plus[i]);
        if (i > 0U) {
            lv_obj_t *toggle = make_button(s_node_rows[i], "BAT", 120, 9, 28, 26);
            s_node_enable_labels[i - 1U] = lv_obj_get_child(toggle, 0);
            lv_obj_add_event_cb(toggle, node_enable_cb, LV_EVENT_CLICKED,
                                (void *)(intptr_t)(1U << (i - 1U)));
        }
    }

    lv_obj_t *node_buzzer = make_button(s_node_set, "COI NODE", 4, 190, 152, 32);
    s_buzzer_node_label = lv_obj_get_child(node_buzzer, 0);
    lv_obj_add_event_cb(node_buzzer, node_buzzer_cb, LV_EVENT_CLICKED, (void *)0);
    lv_obj_t *gw_buzzer = make_button(s_node_set, "COI GW", 164, 190, 152, 32);
    s_buzzer_gw_label = lv_obj_get_child(gw_buzzer, 0);
    lv_obj_add_event_cb(gw_buzzer, node_buzzer_cb, LV_EVENT_CLICKED, (void *)1);

    node_set_refresh();
}

static void net_set_build(void)
{
    s_net_set = lv_obj_create(NULL);
    style_screen(s_net_set);
    s_net_top = make_card(s_net_set, 4, 2, 312, 34);
    lv_obj_set_style_border_width(s_net_top, 0, LV_PART_MAIN);
    lv_obj_t *back = make_button(s_net_top, "<", 3, 4, 30, 26);
    lv_obj_add_event_cb(back, open_home_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *title = lv_label_create(s_net_top);
    lv_label_set_text(title, "CAI DAT HE THONG");
    lv_obj_set_pos(title, 42, 8);
    lv_obj_set_style_text_font(title, &ui_font_vn_14, LV_PART_MAIN);

    s_net_status = lv_label_create(s_net_set);
    lv_obj_set_pos(s_net_status, 8, 40);
    lv_obj_set_size(s_net_status, 304, 24);
    lv_obj_set_style_text_font(s_net_status, &ui_font_vn_14, LV_PART_MAIN);
    const char *mode_names[4] = {"WIFI", "4G", "AUTO", "OFF"};
    const hmi_net_mode_t modes[4] = {HMI_NET_MODE_WIFI, HMI_NET_MODE_4G,
                                     HMI_NET_MODE_AUTO, HMI_NET_MODE_OFF};
    for (uint32_t i = 0; i < 4; ++i) {
        s_net_mode_buttons[i] = make_button(s_net_set, mode_names[i],
                                             4 + (int32_t)i * 78, 68, 74, 30);
        lv_obj_add_event_cb(s_net_mode_buttons[i], net_mode_cb, LV_EVENT_CLICKED,
                            (void *)(intptr_t)modes[i]);
    }

    lv_obj_t *wifi = make_button(s_net_set, "WIFI SSID/PASS", 4, 104, 156, 30);
    lv_obj_add_event_cb(wifi, open_wifi_panel_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *reconnect = make_button(s_net_set, "KET NOI LAI", 164, 104, 152, 30);
    lv_obj_add_event_cb(reconnect, reconnect_cb, LV_EVENT_CLICKED, NULL);

    s_net_mqtt_button = make_button(s_net_set, "MQTT BAT", 4, 142, 102, 30);
    lv_obj_add_event_cb(s_net_mqtt_button, mqtt_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *mute = make_button(s_net_set, "MUTE COI", 109, 142, 102, 30);
    lv_obj_set_style_bg_color(mute, lv_color_hex(0xF0123D), LV_PART_MAIN);
    lv_obj_add_event_cb(mute, mute_cb, LV_EVENT_CLICKED, NULL);
    s_net_demo_button = make_button(s_net_set, "DEMO TAT", 214, 142, 102, 30);
    lv_obj_add_event_cb(s_net_demo_button, demo_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *brightness_title = lv_label_create(s_net_set);
    lv_label_set_text(brightness_title, "DO SANG");
    lv_obj_set_pos(brightness_title, 8, 198);
    lv_obj_set_width(brightness_title, 64);
    lv_obj_set_style_text_font(brightness_title, &ui_font_vn_14, LV_PART_MAIN);
    const uint8_t levels[] = {30, 60, 100};
    for (uint32_t i = 0; i < 3; ++i) {
        char text[8];
        snprintf(text, sizeof(text), "%u%%", levels[i]);
        lv_obj_t *button = make_button(s_net_set, text, 78 + (int32_t)i * 78,
                                       190, 72, 30);
        lv_obj_add_event_cb(button, brightness_cb, LV_EVENT_CLICKED,
                            (void *)(intptr_t)levels[i]);
    }

    s_wifi_panel = lv_obj_create(s_net_set);
    lv_obj_set_pos(s_wifi_panel, 0, 0);
    lv_obj_set_size(s_wifi_panel, 320, 240);
    lv_obj_set_style_bg_color(s_wifi_panel, lv_color_hex(0x071423), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_wifi_panel, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_wifi_panel, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_wifi_panel, 0, LV_PART_MAIN);
    lv_obj_clear_flag(s_wifi_panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_wifi_panel, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *wifi_title = lv_label_create(s_wifi_panel);
    lv_label_set_text(wifi_title, "CAU HINH WIFI");
    lv_obj_set_pos(wifi_title, 8, 6);
    lv_obj_set_style_text_font(wifi_title, &ui_font_vn_14, LV_PART_MAIN);
    set_label_color(wifi_title, lv_color_white());

    s_wifi_ssid = lv_textarea_create(s_wifi_panel);
    lv_obj_set_pos(s_wifi_ssid, 6, 30);
    lv_obj_set_size(s_wifi_ssid, 308, 28);
    lv_textarea_set_one_line(s_wifi_ssid, true);
    lv_textarea_set_placeholder_text(s_wifi_ssid, "Ten Wi-Fi (SSID)");
    lv_obj_add_event_cb(s_wifi_ssid, wifi_textarea_focus_cb, LV_EVENT_FOCUSED, NULL);

    s_wifi_password = lv_textarea_create(s_wifi_panel);
    lv_obj_set_pos(s_wifi_password, 6, 62);
    lv_obj_set_size(s_wifi_password, 308, 28);
    lv_textarea_set_one_line(s_wifi_password, true);
    lv_textarea_set_password_mode(s_wifi_password, true);
    lv_textarea_set_placeholder_text(s_wifi_password, "Mat khau");
    lv_obj_add_event_cb(s_wifi_password, wifi_textarea_focus_cb, LV_EVENT_FOCUSED, NULL);

    lv_obj_t *save_wifi = make_button(s_wifi_panel, "LUU", 6, 94, 148, 26);
    lv_obj_add_event_cb(save_wifi, wifi_save_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *cancel_wifi = make_button(s_wifi_panel, "HUY", 166, 94, 148, 26);
    lv_obj_add_event_cb(cancel_wifi, close_wifi_panel_cb, LV_EVENT_CLICKED, NULL);

    s_wifi_keyboard = lv_keyboard_create(s_wifi_panel);
    lv_obj_set_pos(s_wifi_keyboard, 0, 124);
    lv_obj_set_size(s_wifi_keyboard, 320, 116);
    lv_keyboard_set_textarea(s_wifi_keyboard, s_wifi_ssid);
    net_set_refresh();
}

static void build_ui(void)
{
    build_home();
    detail_build();
    node_set_build();
    net_set_build();
    s_last_theme_dark = false;
    apply_theme();
    home_refresh();
    lv_timer_create(ui_refresh_cb, 500, NULL);
}

void ui_hmi_init(lv_display_t *disp)
{
    (void)disp;
    build_ui();
    lv_screen_load(s_home);
}
