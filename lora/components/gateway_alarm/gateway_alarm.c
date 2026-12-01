#include "gateway_alarm.h"

#include "board_config.h"
#include "driver/gpio.h"
#include "esp_err.h"

static bool s_node_online;
static bool s_alert_active;
static bool s_net_connected;
static bool s_link_led_on;
static bool s_alarm_led_on;
static bool s_sys_led_on;
static bool s_state_initialized;
static uint32_t s_last_link_toggle_ms;
static uint32_t s_last_alarm_toggle_ms;
static uint32_t s_last_sys_toggle_ms;

static void advance_blink(uint32_t now_ms, uint32_t interval_ms,
                          uint32_t *last_toggle_ms, bool *led_on)
{
    const uint32_t toggle_count =
        (uint32_t)(now_ms - *last_toggle_ms) / interval_ms;

    if (toggle_count == 0U) return;
    if ((toggle_count & 1U) != 0U) *led_on = !*led_on;
    *last_toggle_ms += toggle_count * interval_ms;
}

bool gateway_alarm_should_sound(bool node_online, uint8_t alert_mask,
                                bool buzzer_enabled)
{
    /* Keep link-loss reporting visual; sound only for an online node alarm. */
    return buzzer_enabled && node_online && alert_mask != 0U;
}

esp_err_t gateway_alarm_init(void)
{
    s_node_online = false;
    s_alert_active = false;
    s_net_connected = false;
    s_link_led_on = false;
    s_alarm_led_on = false;
    s_sys_led_on = false;
    s_state_initialized = false;
    s_last_link_toggle_ms = 0U;
    s_last_alarm_toggle_ms = 0U;
    s_last_sys_toggle_ms = 0U;

    gpio_reset_pin(GATEWAY_LED_SYSTEM_PIN);
    gpio_set_direction(GATEWAY_LED_SYSTEM_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(GATEWAY_LED_SYSTEM_PIN, GATEWAY_LED_IDLE_LEVEL);

    gpio_reset_pin(GATEWAY_LED_LINK_PIN);
    gpio_set_direction(GATEWAY_LED_LINK_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(GATEWAY_LED_LINK_PIN, GATEWAY_LED_IDLE_LEVEL);

    gpio_reset_pin(GATEWAY_LED_ALARM_PIN);
    gpio_set_direction(GATEWAY_LED_ALARM_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(GATEWAY_LED_ALARM_PIN, GATEWAY_LED_IDLE_LEVEL);

#if GATEWAY_BUZZER_PIN >= 0
    gpio_reset_pin(GATEWAY_BUZZER_PIN);
    gpio_set_direction(GATEWAY_BUZZER_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(GATEWAY_BUZZER_PIN, 0);
#endif
    return ESP_OK;
}

void gateway_alarm_update(bool node_online, uint8_t alert_mask,
                          bool buzzer_enabled, uint32_t now_ms)
{
    const bool alert_active = node_online && alert_mask != 0U;
    if (!s_state_initialized || node_online != s_node_online ||
        alert_active != s_alert_active) {
        s_state_initialized = true;
        s_node_online = node_online;
        s_alert_active = alert_active;
        s_alarm_led_on = alert_active;
        s_last_alarm_toggle_ms = now_ms;
        s_sys_led_on = alert_active;
        s_last_sys_toggle_ms = now_ms;
    }

#if GATEWAY_BUZZER_PIN >= 0
    gpio_set_level(GATEWAY_BUZZER_PIN,
                   gateway_alarm_should_sound(node_online, alert_mask,
                                               buzzer_enabled) ? 1 : 0);
#else
    (void)buzzer_enabled;
#endif
}

void gateway_alarm_set_net_connected(bool net_connected, uint32_t now_ms)
{
    if (net_connected != s_net_connected) {
        s_net_connected = net_connected;
        s_link_led_on = net_connected;
        s_last_link_toggle_ms = now_ms;
        gpio_set_level(GATEWAY_LED_LINK_PIN,
                       s_link_led_on ? GATEWAY_LED_ACTIVE_LEVEL
                                     : GATEWAY_LED_IDLE_LEVEL);
    }
}

void gateway_alarm_tick(uint32_t now_ms)
{
    /* LED IO45: nhap nhay 700ms khi Wi-Fi hoac 4G da ket noi, tat han khi mat mang */
    if (s_net_connected) {
        advance_blink(now_ms, GATEWAY_LINK_BLINK_MS,
                      &s_last_link_toggle_ms, &s_link_led_on);
    } else {
        s_link_led_on = false;
    }

    if (s_node_online) {
        if (s_alert_active) {
            advance_blink(now_ms, GATEWAY_ALERT_BLINK_MS,
                          &s_last_alarm_toggle_ms, &s_alarm_led_on);
        } else {
            s_alarm_led_on = false;
        }
    } else {
        advance_blink(now_ms, GATEWAY_OFFLINE_ALARM_BLINK_MS,
                      &s_last_alarm_toggle_ms, &s_alarm_led_on);
    }

    /* LED IO38 (D3): binh thuong tat han; khi co canh bao vuot nguong nhay nhanh 300ms */
    if (s_alert_active) {
        advance_blink(now_ms, GATEWAY_SYS_ALERT_BLINK_MS,
                      &s_last_sys_toggle_ms, &s_sys_led_on);
    } else {
        s_sys_led_on = false;
    }

    gpio_set_level(GATEWAY_LED_SYSTEM_PIN,
                   s_sys_led_on ? GATEWAY_LED_ACTIVE_LEVEL
                                : GATEWAY_LED_IDLE_LEVEL);
    gpio_set_level(GATEWAY_LED_LINK_PIN,
                   s_link_led_on ? GATEWAY_LED_ACTIVE_LEVEL
                                 : GATEWAY_LED_IDLE_LEVEL);
    gpio_set_level(GATEWAY_LED_ALARM_PIN,
                   s_alarm_led_on
                       ? GATEWAY_LED_ACTIVE_LEVEL : GATEWAY_LED_IDLE_LEVEL);
}
