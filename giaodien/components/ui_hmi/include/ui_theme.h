#pragma once

#include <stdbool.h>
#include "lvgl.h"
#include "hmi_model.h"

typedef struct {
    bool is_dark;
    lv_color_t bg;
    lv_color_t topbar;
    lv_color_t card;
    lv_color_t card2;
    lv_color_t border;
    lv_color_t divider;
    lv_color_t text;
    lv_color_t sub;
    lv_color_t muted;
    lv_color_t btn_bg;
    lv_color_t btn_border;
    lv_color_t primary;
    lv_color_t primary_txt;
    lv_color_t green;
    lv_color_t green_bg;
    lv_color_t amber;
    lv_color_t amber_bg;
    lv_color_t red;
    lv_color_t red_bg;
    lv_color_t purple;
    lv_color_t purple_bg;
    lv_color_t track;
    lv_color_t val_v;
    lv_color_t val_a;
    lv_color_t val_w;
    lv_color_t val_kwh;
    lv_color_t val_t;
    lv_color_t val_h;
    lv_color_t node_acc[HMI_NODE_COUNT];
} ui_palette_t;

const ui_palette_t *ui_theme_palette(bool dark);
lv_color_t ui_theme_bg(void);
lv_color_t ui_theme_text(void);
lv_color_t ui_node_color(hmi_node_state_t state);
