#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Khoi tao SPI3 DMA, ILI9341, PWM den nen va LVGL port (Core 1). */
esp_err_t bsp_lcd_init(lv_display_t **out_disp);

/* Chinh do sang den nen LCD (0..100%) qua LEDC PWM GPIO4. */
void bsp_lcd_set_brightness(uint8_t percent);

/* Lay gia tri do sang hien tai (0..100%). */
uint8_t bsp_lcd_get_brightness(void);

#ifdef __cplusplus
}
#endif
