#include "bsp_lcd.h"
#include "bsp_touch.h"
#include "board_config.h"
#include "hmi_model.h"
#include "hmi_proto.h"
#include "ui_hmi.h"

#include "esp_lvgl_port.h"
#include "esp_log.h"

static const char *TAG = "main";

void app_main(void)
{
    ESP_ERROR_CHECK(hmi_model_init());

    lv_display_t *disp = NULL;
    ESP_ERROR_CHECK(bsp_lcd_init(&disp));
    ESP_ERROR_CHECK(bsp_touch_init(disp));

    ESP_ERROR_CHECK(lvgl_port_lock(1000) ? ESP_OK : ESP_ERR_TIMEOUT);
    ui_hmi_init(disp);
    lvgl_port_unlock();

    ESP_ERROR_CHECK(hmi_proto_start());
    ESP_LOGI(TAG, "HMI ready: LCD, touch, UI and UART2 initialized");
}