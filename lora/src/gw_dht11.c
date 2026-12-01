#include "gw_dht11.h"
#include "board_config.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "gw_dht11";
static portMUX_TYPE s_dht_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_inited = false;

esp_err_t gw_dht11_init(void)
{
    const gpio_config_t io = {
        .pin_bit_mask = (1ULL << GATEWAY_DHT11_PIN),
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    const esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "DHT11 GPIO%d config failed: %s", GATEWAY_DHT11_PIN, esp_err_to_name(err));
        return err;
    }
    gpio_set_level(GATEWAY_DHT11_PIN, 1);
    s_inited = true;
    ESP_LOGI(TAG, "Gateway DHT11 initialized on GPIO%d (OD + internal pull-up)", GATEWAY_DHT11_PIN);
    return ESP_OK;
}

static int wait_level_us(int expected_level, int timeout_us)
{
    const int64_t t0 = esp_timer_get_time();
    while (gpio_get_level(GATEWAY_DHT11_PIN) == expected_level) {
        const int elapsed = (int)(esp_timer_get_time() - t0);
        if (elapsed > timeout_us) {
            return -1;
        }
    }
    return (int)(esp_timer_get_time() - t0);
}

static bool dht11_read_once(uint8_t data[5], bool use_critical)
{
    /* Tin hieu Start: keo LOW >= 18 ms (dung vTaskDelay de khong chiem CPU) */
    gpio_set_level(GATEWAY_DHT11_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(20));

    if (use_critical) {
        portENTER_CRITICAL(&s_dht_mux);
    }

    /* Nha bus len HIGH 25-40 us de DHT11 phan hoi */
    gpio_set_level(GATEWAY_DHT11_PIN, 1);
    esp_rom_delay_us(30);

    bool ok = true;
    /* Cho DHT11 keo LOW ~80us -> HIGH ~80us */
    if (wait_level_us(1, 120) < 0) ok = false;
    if (ok && wait_level_us(0, 120) < 0) ok = false;
    if (ok && wait_level_us(1, 120) < 0) ok = false;

    if (ok) {
        for (int i = 0; i < 5; ++i) data[i] = 0U;
        for (int bit = 0; bit < 40; ++bit) {
            /* Moi bit bat dau bang ~50us LOW */
            if (wait_level_us(0, 100) < 0) {
                ok = false;
                break;
            }
            /* Do do rong muc HIGH: ~26-28us = bit 0, ~70us = bit 1 */
            const int hi_us = wait_level_us(1, 120);
            if (hi_us < 0) {
                ok = false;
                break;
            }
            data[bit / 8] <<= 1U;
            if (hi_us > 42) {
                data[bit / 8] |= 1U;
            }
        }
    }

    if (use_critical) {
        portEXIT_CRITICAL(&s_dht_mux);
    }
    gpio_set_level(GATEWAY_DHT11_PIN, 1);

    if (!ok) {
        return false;
    }

    const uint8_t sum = (uint8_t)((data[0] + data[1] + data[2] + data[3]) & 0xFFU);
    if (sum != data[4]) {
        return false;
    }
    /* Kiem tra mien gia tri hop le cua DHT11 (RH 5..99%, T 0..60 C) */
    if (data[0] < 5U || data[0] > 99U || data[2] > 60U) {
        return false;
    }
    return true;
}

bool gw_dht11_read(int16_t *out_temp_x10, uint16_t *out_hum_pct)
{
    if (!s_inited || out_temp_x10 == NULL || out_hum_pct == NULL) {
        return false;
    }

    uint8_t raw[5] = {0};
    /* Lan 1 doc binh thuong (khong tat ngat); neu bi gian doan Wi-Fi/LoRa thi lan 2..3 dung critical */
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (attempt > 0) {
            vTaskDelay(pdMS_TO_TICKS(60));
        }
        if (dht11_read_once(raw, attempt > 0)) {
            const uint8_t dec = (raw[3] <= 9U) ? raw[3] : 0U;
            *out_temp_x10 = (int16_t)((int16_t)raw[2] * 10 + (int16_t)dec);
            *out_hum_pct = (uint16_t)raw[0];
            return true;
        }
    }
    return false;
}
