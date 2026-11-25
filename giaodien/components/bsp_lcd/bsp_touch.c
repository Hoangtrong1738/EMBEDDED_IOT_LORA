#include "bsp_touch.h"
#include "board_config.h"

#include <string.h>
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_intr_alloc.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "bsp_touch";

/* Lenh doc XPT2046 (12-bit, differential mode):
 * bit7=START(1), bit6..4=A2..A0, bit3=MODE(0=12b), bit2=SER/DFR(0=diff), bit1..0=PD1..0
 * PD=01 giu ADC on dinh giua cac mau, mau cuoi dung PD=00 de kich lai PENIRQ. */
#define XPT_CMD_Z1_KEEP_ON  0xB1U
#define XPT_CMD_X_KEEP_ON   0xD1U
#define XPT_CMD_Y_KEEP_ON   0x91U
#define XPT_CMD_Y_PWR_DOWN  0x90U

static spi_device_handle_t s_touch_spi = NULL;
static int32_t s_last_x = 0;
static int32_t s_last_y = 0;
static bool s_touch_pressed;
static bool s_touch_invalid_logged;
#if TOUCH_PIN_IRQ >= 0
static int s_last_touch_irq = -1;
static portMUX_TYPE s_touch_irq_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_touch_irq_pending;
static uint32_t s_touch_last_poll_ms;

static void IRAM_ATTR touch_irq_isr(void *arg)
{
    (void)arg;
    portENTER_CRITICAL_ISR(&s_touch_irq_mux);
    s_touch_irq_pending = true;
    portEXIT_CRITICAL_ISR(&s_touch_irq_mux);
}
#endif

static uint16_t xpt_read_raw_locked(uint8_t cmd)
{
    uint8_t tx[3] = { cmd, 0x00U, 0x00U };
    uint8_t rx[3] = { 0U, 0U, 0U };
    spi_transaction_t t = {
        .length = 24,
        .tx_buffer = tx,
        .rx_buffer = rx,
    };
    if (spi_device_polling_transmit(s_touch_spi, &t) != ESP_OK) {
        return 0U;
    }
    return (uint16_t)((((uint16_t)rx[1] << 8U) | rx[2]) >> 3U) & 0x0FFFU;
}

static void sort_u16(uint16_t *arr, int n)
{
    for (int i = 1; i < n; ++i) {
        uint16_t key = arr[i];
        int j = i - 1;
        while (j >= 0 && arr[j] > key) {
            arr[j + 1] = arr[j];
            --j;
        }
        arr[j + 1] = key;
    }
}

static int32_t map_clamp(int32_t v, int32_t in_min, int32_t in_max, int32_t out_max)
{
    if (in_max <= in_min) {
        return 0;
    }
    if (v < in_min) v = in_min;
    if (v > in_max) v = in_max;
    return (v - in_min) * out_max / (in_max - in_min);
}

static bool touch_sample(int32_t *out_x, int32_t *out_y)
{
    if (s_touch_spi == NULL) {
        return false;
    }

    if (spi_device_acquire_bus(s_touch_spi, pdMS_TO_TICKS(20)) != ESP_OK) {
        return false;
    }

    uint16_t z_samples[TOUCH_SAMPLE_COUNT];
    uint16_t x_samples[TOUCH_SAMPLE_COUNT];
    uint16_t y_samples[TOUCH_SAMPLE_COUNT];

    /* Doc bo 1 mau dau de on dinh dien ap cau chia dien tro */
    (void)xpt_read_raw_locked(XPT_CMD_Z1_KEEP_ON);

    for (int i = 0; i < TOUCH_SAMPLE_COUNT; ++i) {
        z_samples[i] = xpt_read_raw_locked(XPT_CMD_Z1_KEEP_ON);
        x_samples[i] = xpt_read_raw_locked(XPT_CMD_X_KEEP_ON);
        y_samples[i] = xpt_read_raw_locked((i == TOUCH_SAMPLE_COUNT - 1)
                                               ? XPT_CMD_Y_PWR_DOWN
                                               : XPT_CMD_Y_KEEP_ON);
    }

    spi_device_release_bus(s_touch_spi);

    sort_u16(z_samples, TOUCH_SAMPLE_COUNT);
    sort_u16(x_samples, TOUCH_SAMPLE_COUNT);
    sort_u16(y_samples, TOUCH_SAMPLE_COUNT);

    const uint16_t z1 = z_samples[TOUCH_SAMPLE_COUNT / 2];
    const uint16_t raw_x = x_samples[TOUCH_SAMPLE_COUNT / 2];
    const uint16_t raw_y = y_samples[TOUCH_SAMPLE_COUNT / 2];

    if (z1 < TOUCH_Z1_MIN || raw_x == 0U || raw_x >= 4095U || raw_y == 0U || raw_y >= 4095U) {
        return false;
    }

    int32_t rx_val = (int32_t)raw_x;
    int32_t ry_val = (int32_t)raw_y;

#if TOUCH_SWAP_XY
    int32_t px = map_clamp(ry_val, TOUCH_RAW_Y_MIN, TOUCH_RAW_Y_MAX, LCD_LOGICAL_H_RES - 1);
    int32_t py = map_clamp(rx_val, TOUCH_RAW_X_MIN, TOUCH_RAW_X_MAX, LCD_LOGICAL_V_RES - 1);
#else
    int32_t px = map_clamp(rx_val, TOUCH_RAW_X_MIN, TOUCH_RAW_X_MAX, LCD_LOGICAL_H_RES - 1);
    int32_t py = map_clamp(ry_val, TOUCH_RAW_Y_MIN, TOUCH_RAW_Y_MAX, LCD_LOGICAL_V_RES - 1);
#endif

#if TOUCH_MIRROR_X
    px = (LCD_LOGICAL_H_RES - 1) - px;
#endif
#if TOUCH_MIRROR_Y
    py = (LCD_LOGICAL_V_RES - 1) - py;
#endif

    if (px < 0) px = 0;
    if (px >= LCD_LOGICAL_H_RES) px = LCD_LOGICAL_H_RES - 1;
    if (py < 0) py = 0;
    if (py >= LCD_LOGICAL_V_RES) py = LCD_LOGICAL_V_RES - 1;

    *out_x = px;
    *out_y = py;
    return true;
}

static void lvgl_touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
#if TOUCH_PIN_IRQ >= 0
    const int irq_level = gpio_get_level((gpio_num_t)TOUCH_PIN_IRQ);
    if (irq_level != s_last_touch_irq) {
        ESP_LOGI(TAG, "XPT2046 T_IRQ=%d", irq_level);
        s_last_touch_irq = irq_level;
    }
    portENTER_CRITICAL(&s_touch_irq_mux);
    const bool irq_pending = s_touch_irq_pending;
    s_touch_irq_pending = false;
    portEXIT_CRITICAL(&s_touch_irq_mux);

    const uint32_t now_ms = lv_tick_get();
    const bool fallback_poll_due = (uint32_t)(now_ms - s_touch_last_poll_ms) >= 50U;
    if (irq_level != 0 && !irq_pending && !fallback_poll_due) {
        s_touch_pressed = false;
        s_touch_invalid_logged = false;
        data->point.x = s_last_x;
        data->point.y = s_last_y;
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }
    s_touch_last_poll_ms = now_ms;
#endif
    int32_t x = 0;
    int32_t y = 0;
    if (touch_sample(&x, &y)) {
        s_last_x = x;
        s_last_y = y;
        if (!s_touch_pressed) {
            ESP_LOGI(TAG, "Touch press x=%ld y=%ld", (long)x, (long)y);
        }
        s_touch_pressed = true;
        s_touch_invalid_logged = false;
        data->point.x = x;
        data->point.y = y;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
#if TOUCH_PIN_IRQ >= 0
        if (irq_level == 0 && !s_touch_invalid_logged) {
            ESP_LOGW(TAG, "T_IRQ active but XPT2046 sample was rejected");
            s_touch_invalid_logged = true;
        } else if (irq_level != 0) {
            s_touch_invalid_logged = false;
        }
#endif
        s_touch_pressed = false;
        data->point.x = s_last_x;
        data->point.y = s_last_y;
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

esp_err_t bsp_touch_init(lv_display_t *disp)
{
    ESP_RETURN_ON_FALSE(disp != NULL, ESP_ERR_INVALID_ARG, TAG, "Display handle is NULL");

    /* Touch dung HSPI rieng, tach hoan toan khoi SPI3 cua ILI9341 */
    const spi_bus_config_t bus_cfg = {
        .mosi_io_num = TOUCH_PIN_MOSI,
        .miso_io_num = TOUCH_PIN_MISO,
        .sclk_io_num = TOUCH_PIN_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 32,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(TOUCH_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO),
                        TAG, "Touch HSPI bus init failed");

#if TOUCH_PIN_IRQ >= 0
    const gpio_config_t irq_cfg = {
        .pin_bit_mask = 1ULL << TOUCH_PIN_IRQ,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&irq_cfg), TAG, "Touch IRQ GPIO config failed");
    const esp_err_t isr_service_err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
    ESP_RETURN_ON_FALSE(isr_service_err == ESP_OK ||
                        isr_service_err == ESP_ERR_INVALID_STATE,
                        isr_service_err, TAG, "Touch IRQ ISR service install failed");
    ESP_RETURN_ON_ERROR(gpio_isr_handler_add((gpio_num_t)TOUCH_PIN_IRQ,
                                             touch_irq_isr, NULL),
                        TAG, "Touch IRQ handler registration failed");
#endif

    const spi_device_interface_config_t dev_cfg = {
        .clock_speed_hz = TOUCH_SPI_HZ,
        .mode = 0,
        .spics_io_num = TOUCH_PIN_CS,
        .queue_size = 4,
    };
    ESP_RETURN_ON_ERROR(spi_bus_add_device(TOUCH_SPI_HOST, &dev_cfg, &s_touch_spi),
                        TAG, "Failed to add XPT2046 to HSPI");

    /* Gui 1 lenh gia de dua XPT2046 vao che do cho PENIRQ */
    if (spi_device_acquire_bus(s_touch_spi, pdMS_TO_TICKS(50)) == ESP_OK) {
        (void)xpt_read_raw_locked(XPT_CMD_Y_PWR_DOWN);
        spi_device_release_bus(s_touch_spi);
    }

    if (!lvgl_port_lock(1000)) {
        ESP_LOGE(TAG, "Failed to lock LVGL for touch registration");
        return ESP_ERR_TIMEOUT;
    }
    lv_indev_t *indev = lv_indev_create();
    if (indev != NULL) {
        lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
        lv_indev_set_display(indev, disp);
        lv_indev_set_read_cb(indev, lvgl_touch_read_cb);
    }
    lvgl_port_unlock();

    ESP_RETURN_ON_FALSE(indev != NULL, ESP_ERR_NO_MEM, TAG, "lv_indev_create failed");
    ESP_LOGI(TAG, "XPT2046 ready on independent HSPI (SCK=IO%d, MOSI=IO%d, MISO=IO%d, CS=IO%d, IRQ=IO%d, 1MHz, median-%d)",
             TOUCH_PIN_SCLK, TOUCH_PIN_MOSI, TOUCH_PIN_MISO,
             TOUCH_PIN_CS, TOUCH_PIN_IRQ, TOUCH_SAMPLE_COUNT);
    return ESP_OK;
}
