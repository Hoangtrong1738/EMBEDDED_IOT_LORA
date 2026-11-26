#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Khoi tao cam ung XPT2046 tren HSPI rieng (loc burst + chong troi khi nha tay + NVS cal). */
esp_err_t bsp_touch_init(lv_display_t *disp);

/* Tra ve true neu da co hieu chuan 4 goc hop le luu trong NVS. */
bool bsp_touch_is_calibrated(void);

/* Tam dung gui su kien click vao LVGL khi dang chay man hieu chuan 4 goc. */
void bsp_touch_set_raw_capture(bool enable);

/* Doc 1 diem raw da loc nhieu (dung cho hieu chuan 4 goc). */
bool bsp_touch_read_raw_point(uint16_t *raw_x, uint16_t *raw_y, uint16_t *z1);

/* Tinh va luu NVS hieu chuan 4 goc: TL, TR, BR, BL voi le margin_x, margin_y (px). */
esp_err_t bsp_touch_apply_4pt_cal(const uint16_t rx[4], const uint16_t ry[4],
                                  int32_t margin_x, int32_t margin_y);

/* Khoi phuc cau hinh cam ung mac dinh trong board_config.h va xoa NVS cal. */
esp_err_t bsp_touch_reset_cal(void);

#ifdef __cplusplus
}
#endif
