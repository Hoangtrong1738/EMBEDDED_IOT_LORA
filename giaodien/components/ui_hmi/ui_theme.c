#include "ui_theme.h"

static ui_palette_t s_light;
static ui_palette_t s_dark;
static bool s_inited = false;

static void init_palettes(void)
{
    if (s_inited) return;
    s_inited = true;

    /* Clean Light SCADA - High Contrast cho man TFT ILI9341 */
    s_light.is_dark     = false;
    s_light.bg          = lv_color_hex(0xD8E4F0);
    s_light.topbar      = lv_color_hex(0xFFFFFF);
    s_light.card        = lv_color_hex(0xFFFFFF);
    s_light.card2       = lv_color_hex(0xEDF4FC);
    s_light.border      = lv_color_hex(0x2C4C6E);
    s_light.divider     = lv_color_hex(0x6B8CAE);
    s_light.text        = lv_color_hex(0x000000);
    s_light.sub         = lv_color_hex(0x111827);
    s_light.muted       = lv_color_hex(0x334155);
    s_light.btn_bg      = lv_color_hex(0xDBE8F6);
    s_light.btn_border  = lv_color_hex(0x3B5F85);
    s_light.primary     = lv_color_hex(0x0066CC);
    s_light.primary_txt = lv_color_hex(0xFFFFFF);
    s_light.green       = lv_color_hex(0x007A33);
    s_light.green_bg    = lv_color_hex(0xC8F7DC);
    s_light.amber       = lv_color_hex(0xB45309);
    s_light.amber_bg    = lv_color_hex(0xFDE68A);
    s_light.red         = lv_color_hex(0xCC0022);
    s_light.red_bg      = lv_color_hex(0xFFD6DC);
    s_light.purple      = lv_color_hex(0x7E22CE);
    s_light.purple_bg   = lv_color_hex(0xEED9FF);
    s_light.track       = lv_color_hex(0xCBD5E1);
    s_light.val_v       = lv_color_hex(0x0047B3);
    s_light.val_a       = lv_color_hex(0x00703C);
    s_light.val_w       = lv_color_hex(0x005C99);
    s_light.val_kwh     = lv_color_hex(0x006B75);
    s_light.val_t       = lv_color_hex(0xC2410C);
    s_light.val_h       = lv_color_hex(0x6D28D9);
    s_light.node_acc[0] = lv_color_hex(0x0066CC);
    s_light.node_acc[1] = lv_color_hex(0x007A33);
    s_light.node_acc[2] = lv_color_hex(0x7E22CE);
    s_light.node_acc[3] = lv_color_hex(0xC2410C);

    /* Phuong an 1: SCADA Midnight Slate - High Contrast toi uu cho ILI9341 TN RGB565 */
    s_dark.is_dark      = true;
    s_dark.bg           = lv_color_hex(0x000000);
    s_dark.topbar       = lv_color_hex(0x0A1B30);
    s_dark.card         = lv_color_hex(0x0F2640);
    s_dark.card2        = lv_color_hex(0x17385C);
    s_dark.border       = lv_color_hex(0x5EC2F2);
    s_dark.divider      = lv_color_hex(0x4A8CC7);
    s_dark.text         = lv_color_hex(0xFFFFFF);
    s_dark.sub          = lv_color_hex(0xF0F6FC);
    s_dark.muted        = lv_color_hex(0xDCEBFF);
    s_dark.btn_bg       = lv_color_hex(0x1C4470);
    s_dark.btn_border   = lv_color_hex(0x66C2FF);
    s_dark.primary      = lv_color_hex(0x0095FF);
    s_dark.primary_txt  = lv_color_hex(0xFFFFFF);
    s_dark.green        = lv_color_hex(0x00E676);
    s_dark.green_bg     = lv_color_hex(0x0A4528);
    s_dark.amber        = lv_color_hex(0xFFD000);
    s_dark.amber_bg     = lv_color_hex(0x4D3800);
    s_dark.red          = lv_color_hex(0xFF3355);
    s_dark.red_bg       = lv_color_hex(0x520C1A);
    s_dark.purple       = lv_color_hex(0xEC66FF);
    s_dark.purple_bg    = lv_color_hex(0x450D54);
    s_dark.track        = lv_color_hex(0x274C77);
    s_dark.val_v        = lv_color_hex(0x4DD4FF);
    s_dark.val_a        = lv_color_hex(0x00FF88);
    s_dark.val_w        = lv_color_hex(0xFFE033);
    s_dark.val_kwh      = lv_color_hex(0x40FFFF);
    s_dark.val_t        = lv_color_hex(0xFFA526);
    s_dark.val_h        = lv_color_hex(0xE58FFF);
    s_dark.node_acc[0]  = lv_color_hex(0x38C6FF);
    s_dark.node_acc[1]  = lv_color_hex(0x00E676);
    s_dark.node_acc[2]  = lv_color_hex(0xD966FF);
    s_dark.node_acc[3]  = lv_color_hex(0xFFA526);
}

const ui_palette_t *ui_theme_palette(bool dark)
{
    init_palettes();
    return dark ? &s_dark : &s_light;
}

lv_color_t ui_theme_bg(void)
{
    hmi_model_t m;
    hmi_model_get_snapshot(&m);
    return ui_theme_palette(m.dark_theme)->bg;
}

lv_color_t ui_theme_text(void)
{
    hmi_model_t m;
    hmi_model_get_snapshot(&m);
    return ui_theme_palette(m.dark_theme)->text;
}

lv_color_t ui_node_color(hmi_node_state_t state)
{
    hmi_model_t m;
    hmi_model_get_snapshot(&m);
    const ui_palette_t *p = ui_theme_palette(m.dark_theme);
    switch (state) {
    case HMI_NODE_WARNING:    return p->amber;
    case HMI_NODE_ALARM:      return p->red;
    case HMI_NODE_SENSOR_ERR: return p->purple;
    case HMI_NODE_OFFLINE:    return p->muted;
    case HMI_NODE_WAIT:       return p->primary;
    case HMI_NODE_ONLINE:     return p->green;
    default:                  return p->muted;
    }
}
