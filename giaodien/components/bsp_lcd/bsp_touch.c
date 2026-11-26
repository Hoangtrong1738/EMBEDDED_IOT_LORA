#include "bsp_touch.h"
#include "board_config.h"

#include <stdlib.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_intr_alloc.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "bsp_touch";

/* Lenh doc XPT2046 (12-bit, differential mode):
 * PD=01 giu ADC + Vref on dinh trong suot burst; mau cuoi PD=00 kich lai PENIRQ. */
#define XPT_CMD_Z1_KEEP_ON   0xB1U
#define XPT_CMD_Z1_PWR_DOWN  0xB0U
#define XPT_CMD_X_KEEP_ON    0xD1U
#define XPT_CMD_Y_KEEP_ON    0x91U
#define XPT_CMD_Y_PWR_DOWN   0x90U

#define XPT_Z1_THRESH        ((TOUCH_Z1_MIN) > 90U ? (TOUCH_Z1_MIN) : 90U)
#define XPT_BURST_N          7
#define XPT_MAX_SPREAD       140U
#define TOUCH_CAL_MAGIC      0x5443414CU
#define TOUCH_CAL_NVS_NS     "touch_cal"
#define TOUCH_CAL_NVS_KEY    "cal_v1"

typedef struct {
    uint32_t magic;
    int32_t raw_x_min;
    int32_t raw_x_max;
    int32_t raw_y_min;
    int32_t raw_y_max;
    uint8_t swap_xy;
    uint8_t mirror_x;
    uint8_t mirror_y;
    uint8_t reserved;
} bsp_touch_cal_t;

static spi_device_handle_t s_touch_spi = NULL;
static bsp_touch_cal_t s_cal;
static bool s_is_calibrated = false;
static int32_t s_last_x = 0;
static int32_t s_last_y = 0;
static bool s_touch_pressed;
static bool s_touch_invalid_logged;
static volatile bool s_raw_capture = false;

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

static void load_default_cal(void)
{
    memset(&s_cal, 0, sizeof(s_cal));
    s_cal.magic = TOUCH_CAL_MAGIC;
    s_cal.raw_x_min = TOUCH_RAW_X_MIN;
    s_cal.raw_x_max = TOUCH_RAW_X_MAX;
    s_cal.raw_y_min = TOUCH_RAW_Y_MIN;
    s_cal.raw_y_max = TOUCH_RAW_Y_MAX;
    s_cal.swap_xy = TOUCH_SWAP_XY ? 1U : 0U;
    s_cal.mirror_x = TOUCH_MIRROR_X ? 1U : 0U;
    s_cal.mirror_y = TOUCH_MIRROR_Y ? 1U : 0U;
}

static void init_nvs_and_load_cal(void)
{
    load_default_cal();
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        (void)nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "NVS init skipped (%s), using default touch cal", esp_err_to_name(err));
        return;
    }

    nvs_handle_t h;
    if (nvs_open(TOUCH_CAL_NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    bsp_touch_cal_t saved;
    size_t len = sizeof(saved);
    if (nvs_get_blob(h, TOUCH_CAL_NVS_KEY, &saved, &len) == ESP_OK &&
        len == sizeof(saved) &&
        saved.magic == TOUCH_CAL_MAGIC &&
        saved.raw_x_max > saved.raw_x_min + 400 &&
        saved.raw_y_max > saved.raw_y_min + 400) {
        s_cal = saved;
        s_is_calibrated = true;
        ESP_LOGI(TAG, "Loaded NVS touch cal: X=[%ld..%ld] Y=[%ld..%ld] swap=%u mx=%u my=%u",
                 (long)s_cal.raw_x_min, (long)s_cal.raw_x_max,
                 (long)s_cal.raw_y_min, (long)s_cal.raw_y_max,
                 (unsigned)s_cal.swap_xy, (unsigned)s_cal.mirror_x, (unsigned)s_cal.mirror_y);
    }
    nvs_close(h);
}

static esp_err_t save_cal_to_nvs(const bsp_touch_cal_t *cal)
{
    nvs_handle_t h;
    ESP_RETURN_ON_ERROR(nvs_open(TOUCH_CAL_NVS_NS, NVS_READWRITE, &h), TAG, "NVS open failed");
    esp_err_t err = nvs_set_blob(h, TOUCH_CAL_NVS_KEY, cal, sizeof(*cal));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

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

/* Doc burst rieng tung kenh (Z1 -> 2 dummy + 7 X -> 2 dummy + 7 Y -> Z1_after)
 * de loai bo nhieu xuyen kenh RC cua lop cam ung dien tro va loai mau troi khi nha tay. */
bool bsp_touch_read_raw_point(uint16_t *raw_x, uint16_t *raw_y, uint16_t *z1_out)
{
    if (s_touch_spi == NULL) {
        return false;
    }

    if (spi_device_acquire_bus(s_touch_spi, portMAX_DELAY) != ESP_OK) {
        return false;
    }

    uint16_t z_pre[3];
    (void)xpt_read_raw_locked(XPT_CMD_Z1_KEEP_ON);
    for (int i = 0; i < 3; ++i) {
        z_pre[i] = xpt_read_raw_locked(XPT_CMD_Z1_KEEP_ON);
    }
    sort_u16(z_pre, 3);
    const uint16_t z1_before = z_pre[1];

    if (z1_before < XPT_Z1_THRESH) {
        (void)xpt_read_raw_locked(XPT_CMD_Z1_PWR_DOWN);
        spi_device_release_bus(s_touch_spi);
        return false;
    }

    uint16_t x_samples[XPT_BURST_N];
    uint16_t y_samples[XPT_BURST_N];

    /* On dinh kenh X truoc khi doc 7 mau lien tiep */
    (void)xpt_read_raw_locked(XPT_CMD_X_KEEP_ON);
    (void)xpt_read_raw_locked(XPT_CMD_X_KEEP_ON);
    for (int i = 0; i < XPT_BURST_N; ++i) {
        x_samples[i] = xpt_read_raw_locked(XPT_CMD_X_KEEP_ON);
    }

    /* On dinh kenh Y truoc khi doc 7 mau lien tiep */
    (void)xpt_read_raw_locked(XPT_CMD_Y_KEEP_ON);
    (void)xpt_read_raw_locked(XPT_CMD_Y_KEEP_ON);
    for (int i = 0; i < XPT_BURST_N; ++i) {
        y_samples[i] = xpt_read_raw_locked(XPT_CMD_Y_KEEP_ON);
    }

    /* Kiem tra lai luc nhan sau khi doc X,Y va bat lai PENIRQ (PD=00) */
    (void)xpt_read_raw_locked(XPT_CMD_Z1_KEEP_ON);
    const uint16_t z1_after = xpt_read_raw_locked(XPT_CMD_Z1_PWR_DOWN);

    spi_device_release_bus(s_touch_spi);

    if (z1_after < XPT_Z1_THRESH) {
        return false;
    }

    sort_u16(x_samples, XPT_BURST_N);
    sort_u16(y_samples, XPT_BURST_N);

    /* Loai bo mau dao dong manh khi tay vua cham hoac sap nhac */
    if ((uint16_t)(x_samples[XPT_BURST_N - 2] - x_samples[1]) > XPT_MAX_SPREAD ||
        (uint16_t)(y_samples[XPT_BURST_N - 2] - y_samples[1]) > XPT_MAX_SPREAD) {
        return false;
    }

    /* Trung binh 3 mau giua (index 2, 3, 4 trong 7 mau) */
    const uint16_t rx = (uint16_t)(((uint32_t)x_samples[2] + x_samples[3] + x_samples[4] + 1U) / 3U);
    const uint16_t ry = (uint16_t)(((uint32_t)y_samples[2] + y_samples[3] + y_samples[4] + 1U) / 3U);

    if (rx == 0U || rx >= 4095U || ry == 0U || ry >= 4095U) {
        return false;
    }

    if (raw_x != NULL) *raw_x = rx;
    if (raw_y != NULL) *raw_y = ry;
    if (z1_out != NULL) *z1_out = (z1_before < z1_after) ? z1_before : z1_after;
    return true;
}

static bool touch_sample(int32_t *out_x, int32_t *out_y, uint16_t *out_rx, uint16_t *out_ry, uint16_t *out_z1)
{
    uint16_t raw_x = 0U, raw_y = 0U, z1 = 0U;
    if (!bsp_touch_read_raw_point(&raw_x, &raw_y, &z1)) {
        return false;
    }

    int32_t px, py;
    if (s_cal.swap_xy != 0U) {
        px = map_clamp((int32_t)raw_y, s_cal.raw_y_min, s_cal.raw_y_max, LCD_LOGICAL_H_RES - 1);
        py = map_clamp((int32_t)raw_x, s_cal.raw_x_min, s_cal.raw_x_max, LCD_LOGICAL_V_RES - 1);
    } else {
        px = map_clamp((int32_t)raw_x, s_cal.raw_x_min, s_cal.raw_x_max, LCD_LOGICAL_H_RES - 1);
        py = map_clamp((int32_t)raw_y, s_cal.raw_y_min, s_cal.raw_y_max, LCD_LOGICAL_V_RES - 1);
    }

    if (s_cal.mirror_x != 0U) {
        px = (LCD_LOGICAL_H_RES - 1) - px;
    }
    if (s_cal.mirror_y != 0U) {
        py = (LCD_LOGICAL_V_RES - 1) - py;
    }

    if (px < 0) px = 0;
    if (px >= LCD_LOGICAL_H_RES) px = LCD_LOGICAL_H_RES - 1;
    if (py < 0) py = 0;
    if (py >= LCD_LOGICAL_V_RES) py = LCD_LOGICAL_V_RES - 1;

    *out_x = px;
    *out_y = py;
    if (out_rx != NULL) *out_rx = raw_x;
    if (out_ry != NULL) *out_ry = raw_y;
    if (out_z1 != NULL) *out_z1 = z1;
    return true;
}

void bsp_touch_set_raw_capture(bool enable)
{
    s_raw_capture = enable;
    if (enable) {
        s_touch_pressed = false;
    }
}

esp_err_t bsp_touch_apply_4pt_cal(const uint16_t rx[4], const uint16_t ry[4],
                                  int32_t margin_x, int32_t margin_y)
{
    /* Thu tu 4 goc: 0=TL(mx,my), 1=TR(W-1-mx,my), 2=BR(W-1-mx,H-1-my), 3=BL(mx,H-1-my) */
    const int32_t span_px_x = (LCD_LOGICAL_H_RES - 1) - 2 * margin_x;
    const int32_t span_px_y = (LCD_LOGICAL_V_RES - 1) - 2 * margin_y;
    if (span_px_x <= 0 || span_px_y <= 0) {
        return ESP_ERR_INVALID_ARG;
    }

    const int32_t dx_rx = ((int32_t)rx[1] + (int32_t)rx[2] - (int32_t)rx[0] - (int32_t)rx[3]) / 2;
    const int32_t dx_ry = ((int32_t)ry[1] + (int32_t)ry[2] - (int32_t)ry[0] - (int32_t)ry[3]) / 2;

    bsp_touch_cal_t cal;
    memset(&cal, 0, sizeof(cal));
    cal.magic = TOUCH_CAL_MAGIC;

    int32_t left_v, right_v, top_v, bot_v;
    if (abs(dx_ry) > abs(dx_rx)) {
        cal.swap_xy = 1U;
        left_v  = ((int32_t)ry[0] + (int32_t)ry[3]) / 2;
        right_v = ((int32_t)ry[1] + (int32_t)ry[2]) / 2;
        top_v   = ((int32_t)rx[0] + (int32_t)rx[1]) / 2;
        bot_v   = ((int32_t)rx[3] + (int32_t)rx[2]) / 2;
    } else {
        cal.swap_xy = 0U;
        left_v  = ((int32_t)rx[0] + (int32_t)rx[3]) / 2;
        right_v = ((int32_t)rx[1] + (int32_t)rx[2]) / 2;
        top_v   = ((int32_t)ry[0] + (int32_t)ry[1]) / 2;
        bot_v   = ((int32_t)ry[3] + (int32_t)ry[2]) / 2;
    }

    cal.mirror_x = (left_v > right_v) ? 1U : 0U;
    cal.mirror_y = (top_v > bot_v) ? 1U : 0U;

    const int32_t lo_h = (left_v < right_v) ? left_v : right_v;
    const int32_t hi_h = (left_v > right_v) ? left_v : right_v;
    const int32_t lo_v = (top_v < bot_v) ? top_v : bot_v;
    const int32_t hi_v = (top_v > bot_v) ? top_v : bot_v;

    if ((hi_h - lo_h) < 600 || (hi_v - lo_v) < 600) {
        ESP_LOGW(TAG, "4pt cal rejected: span too small (h=%ld, v=%ld)",
                 (long)(hi_h - lo_h), (long)(hi_v - lo_v));
        return ESP_ERR_INVALID_ARG;
    }

    const int32_t pad_h = (hi_h - lo_h) * margin_x / span_px_x;
    const int32_t pad_v = (hi_v - lo_v) * margin_y / span_px_y;

    int32_t h_min = lo_h - pad_h;
    int32_t h_max = hi_h + pad_h;
    int32_t v_min = lo_v - pad_v;
    int32_t v_max = hi_v + pad_v;
    if (h_min < 0) h_min = 0;
    if (h_max > 4095) h_max = 4095;
    if (v_min < 0) v_min = 0;
    if (v_max > 4095) v_max = 4095;

    if (cal.swap_xy != 0U) {
        cal.raw_y_min = h_min;
        cal.raw_y_max = h_max;
        cal.raw_x_min = v_min;
        cal.raw_x_max = v_max;
    } else {
        cal.raw_x_min = h_min;
        cal.raw_x_max = h_max;
        cal.raw_y_min = v_min;
        cal.raw_y_max = v_max;
    }

    s_cal = cal;
    s_is_calibrated = true;
    esp_err_t err = save_cal_to_nvs(&s_cal);
    ESP_LOGI(TAG, "Saved 4pt touch cal (%s): X=[%ld..%ld] Y=[%ld..%ld] swap=%u mx=%u my=%u",
             esp_err_to_name(err),
             (long)s_cal.raw_x_min, (long)s_cal.raw_x_max,
             (long)s_cal.raw_y_min, (long)s_cal.raw_y_max,
             (unsigned)s_cal.swap_xy, (unsigned)s_cal.mirror_x, (unsigned)s_cal.mirror_y);
    return err;
}

bool bsp_touch_is_calibrated(void)
{
    return s_is_calibrated;
}

esp_err_t bsp_touch_reset_cal(void)
{
    load_default_cal();
    s_is_calibrated = false;
    nvs_handle_t h;
    if (nvs_open(TOUCH_CAL_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        (void)nvs_erase_key(h, TOUCH_CAL_NVS_KEY);
        (void)nvs_commit(h);
        nvs_close(h);
    }
    return ESP_OK;
}

static void lvgl_touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    if (s_raw_capture) {
        data->point.x = s_last_x;
        data->point.y = s_last_y;
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

#if TOUCH_PIN_IRQ >= 0
    const int irq_level = gpio_get_level((gpio_num_t)TOUCH_PIN_IRQ);
    if (irq_level != s_last_touch_irq) {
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
    int32_t x = 0, y = 0;
    uint16_t rx = 0U, ry = 0U, z1 = 0U;
    if (touch_sample(&x, &y, &rx, &ry, &z1)) {
        s_last_x = x;
        s_last_y = y;
        if (!s_touch_pressed) {
            ESP_LOGI(TAG, "Touch raw=(%u,%u) z1=%u -> x=%ld y=%ld",
                     (unsigned)rx, (unsigned)ry, (unsigned)z1, (long)x, (long)y);
        }
        s_touch_pressed = true;
        s_touch_invalid_logged = false;
        data->point.x = x;
        data->point.y = y;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
#if TOUCH_PIN_IRQ >= 0
        if (irq_level == 0 && !s_touch_invalid_logged) {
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

    init_nvs_and_load_cal();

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
    if (spi_device_acquire_bus(s_touch_spi, portMAX_DELAY) == ESP_OK) {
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
    ESP_LOGI(TAG, "XPT2046 ready on HSPI (burst=%d Z1>=%u X=[%ld..%ld] Y=[%ld..%ld] swap=%u mx=%u my=%u)",
             XPT_BURST_N, (unsigned)XPT_Z1_THRESH,
             (long)s_cal.raw_x_min, (long)s_cal.raw_x_max,
             (long)s_cal.raw_y_min, (long)s_cal.raw_y_max,
             (unsigned)s_cal.swap_xy, (unsigned)s_cal.mirror_x, (unsigned)s_cal.mirror_y);
    return ESP_OK;
}
