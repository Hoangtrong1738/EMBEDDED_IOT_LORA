#pragma once

#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Khoi tao cam ung XPT2046 tren HSPI rieng (loc trung vi 5 mau + Z1) va dang ky LVGL v9 indev. */
esp_err_t bsp_touch_init(lv_display_t *disp);

#ifdef __cplusplus
}
#endif
