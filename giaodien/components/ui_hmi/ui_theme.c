#include "lvgl.h"

#include "hmi_model.h"

extern const lv_font_t ui_font_vn_12;
extern const lv_font_t ui_font_vn_14;
extern const lv_font_t ui_font_vn_16;
extern const lv_font_t ui_font_vn_20;

lv_color_t ui_theme_bg(void)
{
    hmi_model_t m;
    hmi_model_get_snapshot(&m);
    return m.dark_theme ? lv_color_hex(0x071423) : lv_color_hex(0xDCE7F1);
}

lv_color_t ui_theme_text(void)
{
    hmi_model_t m;
    hmi_model_get_snapshot(&m);
    return m.dark_theme ? lv_color_hex(0xF5FAFF) : lv_color_hex(0x10243A);
}

lv_color_t ui_node_color(hmi_node_state_t state)
{
    switch (state) {
    case HMI_NODE_WARNING: return lv_color_hex(0xFFB000);
    case HMI_NODE_ALARM: return lv_color_hex(0xFF1744);
    case HMI_NODE_SENSOR_ERR: return lv_color_hex(0xD500F9);
    case HMI_NODE_OFFLINE: return lv_color_hex(0x90A4AE);
    case HMI_NODE_WAIT: return lv_color_hex(0x40C4FF);
    case HMI_NODE_ONLINE: return lv_color_hex(0x00E676);
    default: return lv_color_hex(0xB0BEC5);
    }
}
