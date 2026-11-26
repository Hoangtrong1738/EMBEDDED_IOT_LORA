#include "bsp_lcd.h"
#include "board_config.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_ili9341.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"

static const char *TAG = "bsp_lcd";
static uint8_t s_brightness_pct = 100U;
static bool s_bl_ready = false;
static uint16_t *s_dma_buffer = NULL;
static SemaphoreHandle_t s_color_done_sem = NULL;

static bool IRAM_ATTR lcd_color_trans_done_cb(esp_lcd_panel_io_handle_t panel_io,
                                               esp_lcd_panel_io_event_data_t *edata,
                                               void *user_ctx)
{
    (void)panel_io;
    (void)edata;
    SemaphoreHandle_t sem = (SemaphoreHandle_t)user_ctx;
    BaseType_t higher_priority_task_woken = pdFALSE;
    xSemaphoreGiveFromISR(sem, &higher_priority_task_woken);
    return higher_priority_task_woken == pdTRUE;
}

static esp_err_t draw_bitmap_sync(esp_lcd_panel_handle_t panel, int x_start, int y_start,
                                  int x_end, int y_end, const void *pixels)
{
    ESP_RETURN_ON_ERROR(esp_lcd_panel_draw_bitmap(panel, x_start, y_start,
                                                 x_end, y_end, pixels),
                        TAG, "LCD bitmap draw failed");
    ESP_RETURN_ON_FALSE(xSemaphoreTake(s_color_done_sem, pdMS_TO_TICKS(1000)) == pdTRUE,
                        ESP_ERR_TIMEOUT, TAG, "LCD DMA transfer timeout");
    return ESP_OK;
}

static esp_err_t ensure_dma_buffer(void)
{
    if (s_dma_buffer != NULL) {
        return ESP_OK;
    }

    const size_t bytes = (size_t)LCD_H_RES * LCD_BUF_LINES * sizeof(uint16_t);
    s_dma_buffer = (uint16_t *)heap_caps_calloc(1U, bytes, MALLOC_CAP_DMA);
    return s_dma_buffer != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

static esp_err_t init_backlight_pwm(void)
{
#if LCD_PIN_BL >= 0
    const ledc_timer_config_t timer_cfg = {
        .speed_mode = LCD_BL_LEDC_MODE,
        .duty_resolution = LEDC_TIMER_8_BIT,
        .timer_num = LCD_BL_LEDC_TIMER,
        .freq_hz = LCD_BL_LEDC_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer_cfg), TAG, "LEDC timer config failed");

    const ledc_channel_config_t ch_cfg = {
        .gpio_num = LCD_PIN_BL,
        .speed_mode = LCD_BL_LEDC_MODE,
        .channel = LCD_BL_LEDC_CHANNEL,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LCD_BL_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_RETURN_ON_ERROR(ledc_channel_config(&ch_cfg), TAG, "LEDC channel config failed");
    s_bl_ready = true;
#endif
    return ESP_OK;
}

void bsp_lcd_set_brightness(uint8_t percent)
{
    if (percent > 100U) {
        percent = 100U;
    }
    s_brightness_pct = percent;
#if LCD_PIN_BL >= 0
    if (!s_bl_ready) {
        return;
    }
    const uint32_t duty = (uint32_t)percent * 255U / 100U;
    (void)ledc_set_duty(LCD_BL_LEDC_MODE, LCD_BL_LEDC_CHANNEL, duty);
    (void)ledc_update_duty(LCD_BL_LEDC_MODE, LCD_BL_LEDC_CHANNEL);
#endif
}

uint8_t bsp_lcd_get_brightness(void)
{
    return s_brightness_pct;
}

static esp_err_t lcd_clear_black(esp_lcd_panel_handle_t panel)
{
    ESP_RETURN_ON_ERROR(ensure_dma_buffer(), TAG, "LCD DMA buffer alloc failed");
    const int lines = LCD_BUF_LINES;
    esp_err_t err = ESP_OK;
    for (int y = 0; y < LCD_V_RES; y += lines) {
        int y_end = y + lines;
        if (y_end > LCD_V_RES) {
            y_end = LCD_V_RES;
        }
        err = draw_bitmap_sync(panel, 0, y, LCD_H_RES, y_end, s_dma_buffer);
        if (err != ESP_OK) {
            break;
        }
    }
    if (err == ESP_OK) {
        err = esp_lcd_panel_mirror(panel, LCD_MIRROR_X, LCD_MIRROR_Y);
    }
    return err;
}

/* Standard 2.8" SPI ILI9341 (MSP2807 / TFT_eSPI / Adafruit) power, VCOM & gamma
 * Replaces esp_lcd_ili9341 WROVER-KIT defaults (0xC5={0x43,0x4C}, 0xC7={0xA0})
 * which cause milky/washed-out contrast on standard 2.8" ILI9341 TN panels.
 * Intentionally omits 0x36 (MADCTL) and 0x3A (COLMOD) so esp_lcd_ili9341 keeps
 * board_config.h orientation & RGB565 settings intact. */
static const ili9341_lcd_init_cmd_t s_ili9341_init_cmds[] = {
    {0xCF, (uint8_t[]){0x00, 0xC1, 0x30}, 3, 0},
    {0xED, (uint8_t[]){0x64, 0x03, 0x12, 0x81}, 4, 0},
    {0xE8, (uint8_t[]){0x85, 0x00, 0x78}, 3, 0},
    {0xCB, (uint8_t[]){0x39, 0x2C, 0x00, 0x34, 0x02}, 5, 0},
    {0xF7, (uint8_t[]){0x20}, 1, 0},
    {0xEA, (uint8_t[]){0x00, 0x00}, 2, 0},
    {0xC0, (uint8_t[]){0x23}, 1, 0},       /* Power Control 1: VRH = 4.60V */
    {0xC1, (uint8_t[]){0x10}, 1, 0},       /* Power Control 2: SAP/BT */
    {0xC5, (uint8_t[]){0x3E, 0x28}, 2, 0}, /* VCOM Control 1: VCOMH=4.25V, VCOML=-1.50V */
    {0xC7, (uint8_t[]){0x86}, 1, 0},       /* VCOM Control 2: deep black offset */
    {0xB1, (uint8_t[]){0x00, 0x18}, 2, 0}, /* Frame Rate: 79Hz */
    {0xF2, (uint8_t[]){0x00}, 1, 0},       /* 3Gamma Function Disable */
    {0x26, (uint8_t[]){0x01}, 1, 0},       /* Gamma curve 1 */
    {0xE0, (uint8_t[]){0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1,
                       0x37, 0x07, 0x10, 0x03, 0x0E, 0x09, 0x00}, 15, 0},
    {0xE1, (uint8_t[]){0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1,
                       0x48, 0x08, 0x0F, 0x0C, 0x31, 0x36, 0x0F}, 15, 0},
    {0xB7, (uint8_t[]){0x07}, 1, 0},
    {0xB6, (uint8_t[]){0x08, 0x82, 0x27}, 3, 0},
};

esp_err_t bsp_lcd_init(lv_display_t **out_disp)
{
    ESP_RETURN_ON_ERROR(init_backlight_pwm(), TAG, "Backlight PWM init failed");

#if TOUCH_PIN_CS >= 0
    /* Keo T_CS len HIGH truoc khi khoi tao LCD de tranh XPT2046 xung dot bus SPI3 */
    const gpio_config_t touch_cs_cfg = {
        .pin_bit_mask = 1ULL << TOUCH_PIN_CS,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&touch_cs_cfg), TAG, "Touch CS GPIO config failed");
    ESP_RETURN_ON_ERROR(gpio_set_level((gpio_num_t)TOUCH_PIN_CS, 1), TAG, "Touch CS pull HIGH failed");
#endif

    /* 1) Khoi tao bus SPI3 (VSPI) rieng cho LCD */
    const spi_bus_config_t bus_cfg = {
        .sclk_io_num = LCD_PIN_SCLK,
        .mosi_io_num = LCD_PIN_MOSI,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_H_RES * LCD_BUF_LINES * sizeof(uint16_t),
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(LCD_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO),
                        TAG, "SPI3 bus init failed");

    s_color_done_sem = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(s_color_done_sem != NULL, ESP_ERR_NO_MEM, TAG,
                        "LCD DMA completion semaphore create failed");

    /* 2) Panel IO SPI cho ILI9341 */
    esp_lcd_panel_io_handle_t io = NULL;
    const esp_lcd_panel_io_spi_config_t io_cfg = {
        .dc_gpio_num = LCD_PIN_DC,
        .cs_gpio_num = LCD_PIN_CS,
        .pclk_hz = LCD_SPI_HZ,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 10,
        .on_color_trans_done = lcd_color_trans_done_cb,
        .user_ctx = s_color_done_sem,
    };
    ESP_RETURN_ON_ERROR(
        esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_SPI_HOST, &io_cfg, &io),
        TAG, "Panel IO SPI init failed");

    /* 3) Driver ILI9341 voi bang VCOM/Gamma chuan cho man 2.8" SPI */
    esp_lcd_panel_handle_t panel = NULL;
    ili9341_vendor_config_t vendor_cfg = {
        .init_cmds = s_ili9341_init_cmds,
        .init_cmds_size = sizeof(s_ili9341_init_cmds) / sizeof(s_ili9341_init_cmds[0]),
    };
    const esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = LCD_PIN_RST,
        .rgb_ele_order = LCD_BGR_ORDER ? LCD_RGB_ELEMENT_ORDER_BGR : LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = &vendor_cfg,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_ili9341(io, &panel_cfg, &panel),
                        TAG, "ILI9341 panel create failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "ILI9341 reset failed");
    vTaskDelay(pdMS_TO_TICKS(50));
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "ILI9341 init failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_swap_xy(panel, LCD_SWAP_XY), TAG, "ILI9341 swap_xy failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_mirror(panel, LCD_MIRROR_X, LCD_MIRROR_Y),
                        TAG, "ILI9341 mirror failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(panel, LCD_INVERT_COLOR),
                        TAG, "ILI9341 invert_color failed");
    ESP_RETURN_ON_ERROR(lcd_clear_black(panel), TAG, "ILI9341 clear GRAM failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(panel, true), TAG, "ILI9341 display on failed");
    /* 4) LVGL port task ghim tren Core 1 */
    lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    lvgl_cfg.task_priority = LVGL_TASK_PRIO;
    lvgl_cfg.task_stack = 7168;
    lvgl_cfg.task_affinity = LVGL_TASK_CORE;
    lvgl_cfg.timer_period_ms = 5;
    ESP_RETURN_ON_ERROR(lvgl_port_init(&lvgl_cfg), TAG, "LVGL port init failed");

    /* 5) Double DMA buffer trong SRAM: 320 x 20 x 2B x 2 = 25.6 KB */
    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = io,
        .panel_handle = panel,
        .buffer_size = LCD_H_RES * LCD_BUF_LINES,
        .double_buffer = true,
        .hres = LCD_H_RES,
        .vres = LCD_V_RES,
        .monochrome = false,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .rotation = {
            .swap_xy = LCD_SWAP_XY,
            .mirror_x = LCD_MIRROR_X,
            .mirror_y = LCD_MIRROR_Y,
        },
        .flags = {
            .buff_dma = true,
            .buff_spiram = false,
            .sw_rotate = false,
            .swap_bytes = true,
            .full_refresh = false,
            .direct_mode = false,
        },
    };
    lv_display_t *disp = lvgl_port_add_disp(&disp_cfg);
    if (disp == NULL) {
        ESP_LOGE(TAG, "Failed to add LVGL display (check DMA-capable heap)");
        return ESP_ERR_NO_MEM;
    }

    bsp_lcd_set_brightness(100U);
    if (out_disp != NULL) {
        *out_disp = disp;
    }
    ESP_LOGI(TAG, "ILI9341 ready %dx%d SPI3=%dMHz buffers=2x%uB free_heap=%luB",
             LCD_H_RES, LCD_V_RES, LCD_SPI_HZ / 1000000,
             (unsigned)(LCD_H_RES * LCD_BUF_LINES * sizeof(uint16_t)),
             (unsigned long)esp_get_free_heap_size());
    return ESP_OK;
}

