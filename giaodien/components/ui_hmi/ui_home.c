#include "ui_hmi.h"
#include "ui_theme.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "bsp_lcd.h"
#include "bsp_touch.h"
#include "esp_log.h"
#include "hmi_model.h"
#include "hmi_proto.h"

extern const lv_font_t ui_font_vn_12;
extern const lv_font_t ui_font_vn_14;
extern const lv_font_t ui_font_vn_16;
extern const lv_font_t ui_font_vn_20;

static const char *TAG = "ui_hmi";

/* 8 man hinh chinh */
static lv_obj_t *s_home;
static lv_obj_t *s_detail;
static lv_obj_t *s_node_set;
static lv_obj_t *s_net_set;
static lv_obj_t *s_gw_info;
static lv_obj_t *s_gw_set;
static lv_obj_t *s_alarm_log;
static lv_obj_t *s_energy;

/* ---- Shared Lively Clock Pill (used on Home, Detail, GW Info, Node P2, Net Set) ---- */
typedef struct {
    lv_obj_t *pill;
    lv_obj_t *h;
    lv_obj_t *col;
    lv_obj_t *m;
    lv_obj_t *s;
} ui_clock_pill_t;

/* ---- Trang chu (2x2 Node grid x 4 thong so V / A / W / C) ---- */
static lv_obj_t *s_home_top;
static lv_obj_t *s_home_net_dot;
static lv_obj_t *s_home_wifi_ico;
static lv_obj_t *s_home_mq_pill;
static lv_obj_t *s_home_mq_lbl;
static lv_obj_t *s_home_status;
static ui_clock_pill_t s_home_clk;
static lv_obj_t *s_home_theme_btn;
static lv_obj_t *s_home_theme_lbl;

static lv_obj_t *s_home_cards[HMI_NODE_COUNT];
static lv_obj_t *s_home_strips[HMI_NODE_COUNT];
static lv_obj_t *s_home_badges[HMI_NODE_COUNT];
static lv_obj_t *s_home_badge_lbls[HMI_NODE_COUNT];
static lv_obj_t *s_home_lamp_box[HMI_NODE_COUNT];
static lv_obj_t *s_home_lamp_bulbs[HMI_NODE_COUNT];
static lv_obj_t *s_home_lamp_bases[HMI_NODE_COUNT];
static lv_obj_t *s_home_lamp_rays[HMI_NODE_COUNT][3];
static lv_obj_t *s_home_st_dots[HMI_NODE_COUNT];
static lv_obj_t *s_home_st_pills[HMI_NODE_COUNT];
static lv_obj_t *s_home_st_lbls[HMI_NODE_COUNT];
static lv_obj_t *s_home_tiles[HMI_NODE_COUNT][4];
static lv_obj_t *s_home_tile_bars[HMI_NODE_COUNT][4];
static lv_obj_t *s_home_tile_vals[HMI_NODE_COUNT][4];

static lv_obj_t *s_home_bot;
static lv_obj_t *s_home_sum_pill;
static lv_obj_t *s_home_sum_lbl;
static lv_obj_t *s_home_kwh_btn;
static lv_obj_t *s_home_gw_btn;
static lv_obj_t *s_home_cfg_btn;

/* ---- Thong so Gateway (DHT tu GW + Wi-Fi + 4G + MQTT + LoRa) ---- */
static lv_obj_t *s_gw_top;
static lv_obj_t *s_gw_back_btn;
static lv_obj_t *s_gw_title;
static lv_obj_t *s_gw_st_pill;
static lv_obj_t *s_gw_st_lbl;
static lv_obj_t *s_gw_set_btn;
static lv_obj_t *s_gw_cards[6];
static lv_obj_t *s_gw_acc_bars[6];
static lv_obj_t *s_gw_caps[6];
static lv_obj_t *s_gw_lims[6];
static lv_obj_t *s_gw_values[6];
static lv_obj_t *s_gw_tracks[2];
static lv_obj_t *s_gw_fills[2];
static lv_obj_t *s_gw_diag;
static ui_clock_pill_t s_gw_clk;
static lv_obj_t *s_gw_alert_box;
static lv_obj_t *s_gw_alert_lbl;

/* ---- Cai dat nguong Gateway (DHT nhiet do / do am / chu ky / coi GW) ---- */
static lv_obj_t *s_gw_set_top;
static lv_obj_t *s_gw_set_back_btn;
static lv_obj_t *s_gw_set_title;
static lv_obj_t *s_gw_set_rst_btn;
static lv_obj_t *s_gw_set_save_btn;
static lv_obj_t *s_gw_set_rows[3];
static lv_obj_t *s_gw_set_names[3];
static lv_obj_t *s_gw_set_vals[3];
static lv_obj_t *s_gw_set_minus[3];
static lv_obj_t *s_gw_set_plus[3];
static lv_obj_t *s_gw_set_en[2];
static lv_obj_t *s_gw_set_en_lbl[2];
static lv_obj_t *s_gw_set_bz_btn;
static lv_obj_t *s_gw_set_bz_lbl;
static lv_obj_t *s_gw_set_note_box;
static lv_obj_t *s_gw_set_note_lbl;

/* ---- Lich su canh bao SCADA ke bang (50 muc - phan trang ao 5 dong/trang + vuot) ---- */
#define UI_LOG_PAGE_ROWS 5U
static lv_obj_t *s_log_top;
static lv_obj_t *s_log_back_btn;
static lv_obj_t *s_log_title;
static lv_obj_t *s_log_gw_temp;
static lv_obj_t *s_log_clear_btn;
static lv_obj_t *s_log_tbl_box;
static lv_obj_t *s_log_hdr;
static lv_obj_t *s_log_hdr_lbls[2];
static lv_obj_t *s_log_hdr_div;
static lv_obj_t *s_log_list;
static lv_obj_t *s_log_empty_lbl;
static lv_obj_t *s_log_rows[UI_LOG_PAGE_ROWS];
static lv_obj_t *s_log_bars[UI_LOG_PAGE_ROWS];
static lv_obj_t *s_log_vdiv[UI_LOG_PAGE_ROWS];
static lv_obj_t *s_log_src_lbls[UI_LOG_PAGE_ROWS];
static lv_obj_t *s_log_msg_lbls[UI_LOG_PAGE_ROWS];
static lv_obj_t *s_log_ts_lbls[UI_LOG_PAGE_ROWS];
static lv_obj_t *s_log_pager;
static lv_obj_t *s_log_prev_btn;
static lv_obj_t *s_log_next_btn;
static lv_obj_t *s_log_page_lbl;
static lv_obj_t *s_log_stat_cards[3];
static lv_obj_t *s_log_stat_caps[3];
static lv_obj_t *s_log_qual_val;
static lv_obj_t *s_log_q_segs[5];
static lv_obj_t *s_log_cnt_box;
static lv_obj_t *s_log_cnt_val;
static lv_obj_t *s_log_state_val;
static uint8_t s_log_page = 0U;
static uint32_t s_log_last_seq = 0U;
static hmi_alarm_log_entry_t s_log_view_buf[HMI_ALARM_LOG_MAX];

/* ---- Bieu do san luong dien nang kWh 7 ngay (kieu M.CT09 + luu NVS) ---- */
static lv_obj_t *s_eng_top;
static lv_obj_t *s_eng_back_btn;
static lv_obj_t *s_eng_title;
static lv_obj_t *s_eng_src_btn;
static lv_obj_t *s_eng_chart_box;
static lv_obj_t *s_eng_sub_lbl;
static lv_obj_t *s_eng_grid[3];
static lv_obj_t *s_eng_ytick[3];
static lv_obj_t *s_eng_bars[HMI_ENERGY_DAYS];
static lv_obj_t *s_eng_bar_vals[HMI_ENERGY_DAYS];
static lv_obj_t *s_eng_bar_days[HMI_ENERGY_DAYS];
static lv_obj_t *s_eng_foot_lbl;
static lv_obj_t *s_eng_stat_cards[3];
static lv_obj_t *s_eng_stat_caps[3];
static lv_obj_t *s_eng_stat_vals[3];
static lv_obj_t *s_eng_stat_subs[3];
static uint8_t s_eng_src = 0U; /* 0=Tong 4 Node, 1..4=Node 01..04 */

/* ---- Chi tiet Node (6 the mau + thanh nguong) ---- */
static lv_obj_t *s_detail_top;
static lv_obj_t *s_detail_nav_btns[3];
static lv_obj_t *s_detail_title;
static lv_obj_t *s_detail_st_dot;
static lv_obj_t *s_detail_st_pill;
static lv_obj_t *s_detail_st_lbl;
static lv_obj_t *s_detail_set_btn;
static lv_obj_t *s_detail_cards[6];
static lv_obj_t *s_detail_acc_bars[6];
static lv_obj_t *s_detail_caps[6];
static lv_obj_t *s_detail_lims[6];
static lv_obj_t *s_detail_values[6];
static lv_obj_t *s_detail_tracks[6];
static lv_obj_t *s_detail_fills[6];
static lv_obj_t *s_detail_diag;
static ui_clock_pill_t s_detail_clk;
static lv_obj_t *s_detail_lamp_pill;
static lv_obj_t *s_detail_lamp_dot;
static lv_obj_t *s_detail_lamp_lbl;
static lv_obj_t *s_detail_alert_box;
static lv_obj_t *s_detail_alert_lbl;

/* ---- Cai dat Node (2 trang: Trang 1 Nguong & Coi, Trang 2 Den & Hen gio) ---- */
static lv_obj_t *s_node_top;
static lv_obj_t *s_node_nav_btns[3];
static lv_obj_t *s_node_title;
static lv_obj_t *s_node_rst_btn;
static lv_obj_t *s_node_save_btn;
static lv_obj_t *s_node_p1;
static lv_obj_t *s_node_p2;
static lv_obj_t *s_node_rows[6];
static lv_obj_t *s_node_names[6];
static lv_obj_t *s_node_values[6];
static lv_obj_t *s_node_minus_btns[6];
static lv_obj_t *s_node_plus_btns[6];
static lv_obj_t *s_node_en_btns[5];
static lv_obj_t *s_node_en_lbls[5];
static lv_obj_t *s_bz_node_btn;
static lv_obj_t *s_bz_node_lbl;
static lv_obj_t *s_bz_gw_btn;
static lv_obj_t *s_bz_gw_lbl;
static lv_obj_t *s_rly_title;
static ui_clock_pill_t s_rly_clk;
static lv_obj_t *s_rly_st_pill;
static lv_obj_t *s_rly_st_lbl;
static lv_obj_t *s_rly_mode_btns[3];
static lv_obj_t *s_rly_sched_rows[2];
static lv_obj_t *s_rly_sched_names[2];
static lv_obj_t *s_rly_sched_vals[2];
static lv_obj_t *s_rly_sched_minus[2];
static lv_obj_t *s_rly_sched_plus[2];
static lv_obj_t *s_rly_cut_btn;
static lv_obj_t *s_rly_cut_lbl;
static lv_obj_t *s_rly_reset_btn;
static lv_obj_t *s_node_pager;
static lv_obj_t *s_node_pg_prev_btn;
static lv_obj_t *s_node_pg_lbl;
static lv_obj_t *s_node_pg_next_btn;
static uint8_t s_node_set_page = 0U;

/* ---- Cai dat Mang & He thong + Ban phim Wi-Fi ---- */
static lv_obj_t *s_net_top;
static lv_obj_t *s_net_back_btn;
static lv_obj_t *s_net_title;
static lv_obj_t *s_net_pill;
static lv_obj_t *s_net_pill_lbl;
static lv_obj_t *s_net_info_card;
static lv_obj_t *s_net_info_line1;
static lv_obj_t *s_net_info_line2;
static ui_clock_pill_t s_net_clk;
static lv_obj_t *s_net_mode_btns[4];
static lv_obj_t *s_net_wifi_btn;
static lv_obj_t *s_net_reconn_btn;
static lv_obj_t *s_net_mqtt_btn;
static lv_obj_t *s_net_mute_btn;
static lv_obj_t *s_net_demo_btn;
static lv_obj_t *s_net_bl_card;
static lv_obj_t *s_net_bl_title;
static lv_obj_t *s_net_bl_slider;
static lv_obj_t *s_net_bl_val_lbl;
static lv_obj_t *s_net_cal_btn;
static lv_obj_t *s_cal_panel;
static lv_obj_t *s_cal_cross_h;
static lv_obj_t *s_cal_cross_v;
static lv_obj_t *s_cal_dot;
static lv_obj_t *s_cal_msg;
static lv_obj_t *s_cal_sub;
static lv_timer_t *s_cal_timer;
static uint8_t s_cal_step;
static uint8_t s_cal_hits;
static uint8_t s_cal_done_ticks;
static bool s_cal_wait_release;
static uint32_t s_cal_acc_x;
static uint32_t s_cal_acc_y;
static uint16_t s_cal_rx[4];
static uint16_t s_cal_ry[4];
static lv_obj_t *s_wifi_panel;
static lv_obj_t *s_wifi_title;
static lv_obj_t *s_wifi_hint;
static lv_obj_t *s_wifi_ssid;
static lv_obj_t *s_wifi_scan_btn;
static lv_obj_t *s_wifi_password;
static lv_obj_t *s_wifi_eye_btn;
static lv_obj_t *s_wifi_eye_lbl;
static lv_obj_t *s_wifi_save_btn;
static lv_obj_t *s_wifi_cancel_btn;
static lv_obj_t *s_wifi_keyboard;
static lv_obj_t *s_wifi_active_ta;
static bool s_wifi_show_pass;
static lv_obj_t *s_scan_panel;
static lv_obj_t *s_scan_title;
static lv_obj_t *s_scan_close_btn;
static lv_obj_t *s_scan_empty_lbl;
static lv_obj_t *s_scan_btns[HMI_WIFI_SCAN_MAX];
static char s_scan_ssids[HMI_WIFI_SCAN_MAX][33];

static uint8_t s_active_node = 0U;
static int8_t s_applied_dark = -1;
static hmi_node_limits_t s_edit_lim;
static bool s_edit_dirty = false;
static uint8_t s_edit_node = 0xFFU;
/* 0=idle, 1=sending, 2=gw_saved, 3=node_synced, 4=err */
static uint8_t s_save_state = 0U;
static uint32_t s_save_ts_ms = 0U;
static uint32_t s_seen_ack_cnt = 0U;
static lv_timer_t *s_auto_commit_timer = NULL;
static lv_timer_t *s_rly_commit_timer = NULL;
static bool s_rly_dirty = false;
static uint8_t s_rly_dirty_node = 0U;
static hmi_gw_limits_t s_edit_gw_lim;
static bool s_gw_saved_flash = false;
static uint32_t s_gw_save_ts_ms = 0U;
static lv_obj_t *s_log_prev_screen = NULL;

/* Tu dong giam sang man hinh (Screen Saver): 2 phut khong cham -> ha ve 15% */
#define UI_SCREEN_DIM_MS   120000U
#define UI_SCREEN_DIM_PCT  15U
static bool s_screen_dimmed = false;

static void detail_build(void);
static void node_set_build(void);
static void net_set_build(void);
static void gw_info_build(void);
static void gw_set_build(void);
static void alarm_log_build(void);
static void energy_build(void);
static void home_refresh(void);
static void detail_refresh(void);
static void node_set_refresh(void);
static void net_set_refresh(void);
static void gw_info_refresh(void);
static void gw_set_refresh(void);
static void alarm_log_refresh(void);
static void energy_refresh(void);
static void node_commit_limits(void);
static void node_flush_pending_commit(void);
static void relay_flush_pending_commit(void);

static void set_txt_c(lv_obj_t *obj, lv_color_t c)
{
    lv_obj_set_style_text_color(obj, c, LV_PART_MAIN);
    lv_obj_set_style_text_opa(obj, LV_OPA_COVER, LV_PART_MAIN);
}

static void style_box(lv_obj_t *obj, lv_color_t bg, lv_color_t border, int32_t bw, int32_t rad)
{
    lv_obj_set_style_opa(obj, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(obj, bg, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_color(obj, border, LV_PART_MAIN);
    lv_obj_set_style_border_opa(obj, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(obj, bw, LV_PART_MAIN);
    lv_obj_set_style_radius(obj, rad, LV_PART_MAIN);
    lv_obj_set_style_pad_all(obj, 0, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(obj, 0, LV_PART_MAIN);
}

static lv_obj_t *make_btn(lv_obj_t *parent, const char *text, int32_t x, int32_t y,
                          int32_t w, int32_t h, const lv_font_t *font)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, 5, LV_PART_MAIN);
    lv_obj_set_style_pad_all(b, 0, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(b, 0, LV_PART_MAIN);
    lv_obj_set_style_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_scrollable(b, false);

    lv_obj_t *lbl = lv_label_create(b);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, font ? font : &ui_font_vn_14, LV_PART_MAIN);
    lv_obj_set_style_text_opa(lbl, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_center(lbl);
    return b;
}

static lv_obj_t *make_panel(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h, int32_t rad)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_radius(obj, rad, LV_PART_MAIN);
    lv_obj_set_style_pad_all(obj, 0, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(obj, 0, LV_PART_MAIN);
    lv_obj_set_style_opa(obj, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_scrollable(obj, false);
    return obj;
}

static void make_clock_pill(ui_clock_pill_t *cp, lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h)
{
    const int32_t ty = (h >= 20) ? 2 : 1;
    const int32_t lx = (w > 84) ? ((w - 74) / 2) : 5;
    cp->pill = make_panel(parent, x, y, w, h, 5);
    lv_obj_set_clickable(cp->pill, false);

    cp->h = lv_label_create(cp->pill);
    lv_obj_set_pos(cp->h, lx, ty);
    lv_obj_set_width(cp->h, 20);
    lv_obj_set_style_text_align(cp->h, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_set_style_text_font(cp->h, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_clickable(cp->h, false);

    cp->col = lv_label_create(cp->pill);
    lv_label_set_text(cp->col, ":");
    lv_obj_set_pos(cp->col, lx + 20, ty - 1);
    lv_obj_set_width(cp->col, 6);
    lv_obj_set_style_text_align(cp->col, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(cp->col, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_clickable(cp->col, false);

    cp->m = lv_label_create(cp->pill);
    lv_obj_set_pos(cp->m, lx + 26, ty);
    lv_obj_set_width(cp->m, 20);
    lv_obj_set_style_text_align(cp->m, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    lv_obj_set_style_text_font(cp->m, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_clickable(cp->m, false);

    cp->s = lv_label_create(cp->pill);
    lv_obj_set_pos(cp->s, lx + 48, ty + 1);
    lv_obj_set_width(cp->s, 26);
    lv_obj_set_style_text_align(cp->s, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    lv_obj_set_style_text_font(cp->s, &lv_font_montserrat_12, LV_PART_MAIN);
    lv_obj_set_clickable(cp->s, false);

    lv_obj_set_hidden(cp->pill, true);
}

static void fmt_wday_date(const struct tm *now_tm, char *buf, size_t len)
{
    static const char *const s_wdays[7] = {"CN", "T2", "T3", "T4", "T5", "T6", "T7"};
    const char *wd = (now_tm->tm_wday >= 0 && now_tm->tm_wday < 7) ? s_wdays[now_tm->tm_wday] : "";
    snprintf(buf, len, "%s %02d/%02d", wd, now_tm->tm_mday, now_tm->tm_mon + 1);
}

static void update_clock_pill(const ui_clock_pill_t *cp, const ui_palette_t *p, lv_color_t bd,
                              const struct tm *now_tm, bool has_time)
{
    if (cp->pill == NULL) return;
    if (!has_time) {
        lv_obj_set_hidden(cp->pill, true);
        return;
    }
    style_box(cp->pill, p->card2, bd, 1, 5);
    set_txt_c(cp->h, p->text);
    set_txt_c(cp->col, bd);
    set_txt_c(cp->m, p->text);
    set_txt_c(cp->s, bd);

    char b_h[4], b_m[4], b_s[6];
    snprintf(b_h, sizeof(b_h), "%02d", now_tm->tm_hour);
    snprintf(b_m, sizeof(b_m), "%02d", now_tm->tm_min);
    snprintf(b_s, sizeof(b_s), ":%02d", now_tm->tm_sec);
    lv_label_set_text(cp->h, b_h);
    lv_label_set_text(cp->m, b_m);
    lv_label_set_text(cp->s, b_s);
    lv_obj_set_style_text_opa(cp->col, (now_tm->tm_sec & 1) ? LV_OPA_30 : LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_hidden(cp->pill, false);
}

static void style_outline_btn(lv_obj_t *btn, lv_color_t bg, lv_color_t bd, lv_color_t txt_c)
{
    style_box(btn, bg, bd, 2, 5);
    lv_obj_t *lbl = lv_obj_get_child(btn, 0);
    if (lbl != NULL) set_txt_c(lbl, txt_c);
}

static void style_solid_btn(lv_obj_t *btn, lv_color_t bg, lv_color_t txt_c)
{
    style_box(btn, bg, bg, 0, 5);
    lv_obj_t *lbl = lv_obj_get_child(btn, 0);
    if (lbl != NULL) set_txt_c(lbl, txt_c);
}

static void report_send_error(const char *command, esp_err_t err)
{
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to send %s: %s", command, esp_err_to_name(err));
    }
}

static lv_color_t param_color(const ui_palette_t *p, uint32_t idx)
{
    switch (idx) {
    case 0: return p->val_v;
    case 1: return p->val_a;
    case 2: return p->val_w;
    case 3: return p->val_kwh;
    case 4: return p->val_t;
    default: return p->val_h;
    }
}

static void apply_theme(bool force)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const int8_t dark_flag = model.dark_theme ? 1 : 0;
    if (!force && s_applied_dark == dark_flag) {
        return;
    }
    s_applied_dark = dark_flag;
    const ui_palette_t *p = ui_theme_palette(model.dark_theme);

    lv_obj_t *screens[8] = {s_home, s_detail, s_node_set, s_net_set, s_gw_info, s_gw_set, s_alarm_log, s_energy};
    for (size_t i = 0; i < 8; ++i) {
        lv_obj_set_style_bg_color(screens[i], p->bg, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(screens[i], LV_OPA_COVER, LV_PART_MAIN);
        set_txt_c(screens[i], p->text);
    }

    /* Home top & bottom bars */
    style_box(s_home_top, p->topbar, p->border, 0, 0);
    lv_obj_set_style_border_side(s_home_top, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_home_top, 2, LV_PART_MAIN);
    set_txt_c(s_home_status, p->sub);
    style_outline_btn(s_home_theme_btn, p->btn_bg, p->btn_border, p->text);
    lv_label_set_text(s_home_theme_lbl, model.dark_theme ? "SÁNG" : "TỐI");

    style_box(s_home_bot, p->topbar, p->border, 0, 0);
    lv_obj_set_style_border_side(s_home_bot, LV_BORDER_SIDE_TOP, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_home_bot, 2, LV_PART_MAIN);
    style_outline_btn(s_home_kwh_btn, p->btn_bg, p->val_kwh, p->val_kwh);
    style_outline_btn(s_home_gw_btn, p->btn_bg, p->btn_border, p->text);
    style_solid_btn(s_home_cfg_btn, p->primary, p->primary_txt);

    /* Detail chrome */
    style_box(s_detail_top, p->topbar, p->border, 0, 0);
    lv_obj_set_style_border_side(s_detail_top, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_detail_top, 2, LV_PART_MAIN);
    for (uint32_t i = 0; i < 3; ++i) {
        style_outline_btn(s_detail_nav_btns[i], p->btn_bg, p->btn_border, p->text);
    }
    style_solid_btn(s_detail_set_btn, p->primary, p->primary_txt);
    for (uint32_t i = 0; i < 6; ++i) {
        const lv_color_t pc = param_color(p, i);
        style_box(s_detail_cards[i], p->card, p->border, 2, 6);
        style_box(s_detail_acc_bars[i], pc, pc, 0, 2);
        set_txt_c(s_detail_caps[i], p->sub);
        set_txt_c(s_detail_lims[i], p->muted);
        style_box(s_detail_tracks[i], p->track, p->track, 0, 2);
    }
    set_txt_c(s_detail_diag, p->sub);

    /* Node settings chrome (2 pages: Nguong & Coi / Den & Hen gio) */
    style_box(s_node_top, p->topbar, p->border, 0, 0);
    lv_obj_set_style_border_side(s_node_top, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_node_top, 2, LV_PART_MAIN);
    for (uint32_t i = 0; i < 3; ++i) {
        style_outline_btn(s_node_nav_btns[i], p->btn_bg, p->btn_border, p->text);
    }
    set_txt_c(s_node_title, p->text);
    style_outline_btn(s_node_rst_btn, p->btn_bg, p->btn_border, p->text);
    style_solid_btn(s_node_save_btn, p->green, model.dark_theme ? lv_color_black() : lv_color_white());
    style_box(s_node_p1, p->bg, p->bg, 0, 0);
    style_box(s_node_p2, p->bg, p->bg, 0, 0);
    for (uint32_t i = 0; i < 6; ++i) {
        style_box(s_node_rows[i], p->card, p->border, 2, 6);
        set_txt_c(s_node_names[i], p->text);
        style_outline_btn(s_node_minus_btns[i], p->btn_bg, p->red, p->red);
        style_outline_btn(s_node_plus_btns[i], p->btn_bg, p->primary, p->primary);
    }
    set_txt_c(s_rly_title, p->text);
    for (uint32_t i = 0; i < 2; ++i) {
        style_box(s_rly_sched_rows[i], p->card, p->border, 2, 6);
        set_txt_c(s_rly_sched_names[i], p->text);
        style_outline_btn(s_rly_sched_minus[i], p->btn_bg, p->red, p->red);
        style_outline_btn(s_rly_sched_plus[i], p->btn_bg, p->primary, p->primary);
    }
    style_outline_btn(s_rly_reset_btn, p->btn_bg, p->primary, p->primary);
    style_box(s_node_pager, p->topbar, p->border, 0, 0);
    lv_obj_set_style_border_side(s_node_pager, LV_BORDER_SIDE_TOP, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_node_pager, 1, LV_PART_MAIN);
    set_txt_c(s_node_pg_lbl, p->text);

    /* Network settings chrome */
    style_box(s_net_top, p->topbar, p->border, 0, 0);
    lv_obj_set_style_border_side(s_net_top, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_net_top, 2, LV_PART_MAIN);
    style_outline_btn(s_net_back_btn, p->btn_bg, p->btn_border, p->text);
    set_txt_c(s_net_title, p->text);
    style_box(s_net_info_card, p->card, p->border, 2, 6);
    set_txt_c(s_net_info_line1, p->text);
    set_txt_c(s_net_info_line2, p->sub);
    style_solid_btn(s_net_wifi_btn, p->primary, p->primary_txt);
    style_outline_btn(s_net_reconn_btn, p->btn_bg, p->btn_border, p->text);
    style_solid_btn(s_net_mute_btn, p->red, lv_color_white());
    style_box(s_net_bl_card, p->card, p->border, 2, 6);
    set_txt_c(s_net_bl_title, p->text);
    style_outline_btn(s_net_cal_btn, p->amber_bg, p->amber, p->amber);

    /* Gateway info chrome */
    style_box(s_gw_top, p->topbar, p->border, 0, 0);
    lv_obj_set_style_border_side(s_gw_top, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_gw_top, 2, LV_PART_MAIN);
    style_outline_btn(s_gw_back_btn, p->btn_bg, p->btn_border, p->text);
    set_txt_c(s_gw_title, p->text);
    style_solid_btn(s_gw_set_btn, p->primary, p->primary_txt);
    const lv_color_t gw_acc[6] = {p->val_t, p->val_h, p->val_v, p->val_kwh, p->val_a, p->val_w};
    for (uint32_t i = 0; i < 6; ++i) {
        style_box(s_gw_cards[i], p->card, p->border, 2, 6);
        style_box(s_gw_acc_bars[i], gw_acc[i], gw_acc[i], 0, 2);
        set_txt_c(s_gw_caps[i], p->sub);
        set_txt_c(s_gw_lims[i], p->muted);
    }
    for (uint32_t i = 0; i < 2; ++i) {
        style_box(s_gw_tracks[i], p->track, p->track, 0, 2);
    }
    set_txt_c(s_gw_diag, p->sub);

    /* Gateway threshold settings chrome */
    style_box(s_gw_set_top, p->topbar, p->border, 0, 0);
    lv_obj_set_style_border_side(s_gw_set_top, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_gw_set_top, 2, LV_PART_MAIN);
    style_outline_btn(s_gw_set_back_btn, p->btn_bg, p->btn_border, p->text);
    set_txt_c(s_gw_set_title, p->text);
    style_outline_btn(s_gw_set_rst_btn, p->btn_bg, p->btn_border, p->text);
    style_solid_btn(s_gw_set_save_btn, p->green, model.dark_theme ? lv_color_black() : lv_color_white());
    for (uint32_t i = 0; i < 3; ++i) {
        style_box(s_gw_set_rows[i], p->card, p->border, 2, 6);
        set_txt_c(s_gw_set_names[i], p->text);
        set_txt_c(s_gw_set_vals[i], p->text);
        style_outline_btn(s_gw_set_minus[i], p->btn_bg, p->red, p->red);
        style_outline_btn(s_gw_set_plus[i], p->btn_bg, p->primary, p->primary);
    }
    style_box(s_gw_set_note_box, p->card, p->border, 2, 6);
    set_txt_c(s_gw_set_note_lbl, p->sub);

    /* Alarm Log SCADA Grid chrome */
    style_box(s_log_top, p->topbar, p->border, 0, 0);
    lv_obj_set_style_border_side(s_log_top, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_log_top, 2, LV_PART_MAIN);
    style_outline_btn(s_log_back_btn, p->btn_bg, p->btn_border, p->text);
    set_txt_c(s_log_title, p->text);
    set_txt_c(s_log_gw_temp, p->val_t);
    style_outline_btn(s_log_clear_btn, p->red_bg, p->red, p->red);

    style_box(s_log_tbl_box, p->card, p->border, 1, 3);
    style_box(s_log_hdr, p->topbar, p->border, 0, 0);
    lv_obj_set_style_border_side(s_log_hdr, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_log_hdr, 1, LV_PART_MAIN);
    for (uint32_t i = 0; i < 2; ++i) set_txt_c(s_log_hdr_lbls[i], p->sub);
    style_box(s_log_hdr_div, p->border, p->border, 0, 0);

    style_box(s_log_list, p->card, p->card, 0, 0);
    set_txt_c(s_log_empty_lbl, p->muted);
    for (uint32_t i = 0; i < UI_LOG_PAGE_ROWS; ++i) {
        style_box(s_log_rows[i], p->card, p->border, 0, 0);
        lv_obj_set_style_border_side(s_log_rows[i], LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
        lv_obj_set_style_border_width(s_log_rows[i], 1, LV_PART_MAIN);
        style_box(s_log_vdiv[i], p->border, p->border, 0, 0);
        set_txt_c(s_log_ts_lbls[i], p->sub);
    }
    style_box(s_log_pager, p->topbar, p->border, 0, 0);
    lv_obj_set_style_border_side(s_log_pager, LV_BORDER_SIDE_TOP, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_log_pager, 1, LV_PART_MAIN);
    style_outline_btn(s_log_prev_btn, p->btn_bg, p->btn_border, p->text);
    style_outline_btn(s_log_next_btn, p->btn_bg, p->btn_border, p->text);
    set_txt_c(s_log_page_lbl, p->text);
    for (uint32_t i = 0; i < 3; ++i) {
        style_box(s_log_stat_cards[i], p->card, p->border, 1, 4);
        set_txt_c(s_log_stat_caps[i], p->sub);
    }

    /* Energy 7-day Chart chrome */
    style_box(s_eng_top, p->topbar, p->border, 0, 0);
    lv_obj_set_style_border_side(s_eng_top, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_eng_top, 2, LV_PART_MAIN);
    style_outline_btn(s_eng_back_btn, p->btn_bg, p->btn_border, p->text);
    set_txt_c(s_eng_title, p->text);
    style_outline_btn(s_eng_src_btn, p->btn_bg, p->val_kwh, p->val_kwh);
    style_box(s_eng_chart_box, p->card, p->border, 1, 4);
    set_txt_c(s_eng_sub_lbl, p->sub);
    set_txt_c(s_eng_foot_lbl, p->muted);
    for (uint32_t i = 0; i < 3; ++i) {
        style_box(s_eng_grid[i], p->border, p->border, 0, 0);
        set_txt_c(s_eng_ytick[i], p->muted);
        style_box(s_eng_stat_cards[i], p->card, p->border, 1, 4);
        set_txt_c(s_eng_stat_caps[i], p->sub);
        set_txt_c(s_eng_stat_vals[i], p->text);
        set_txt_c(s_eng_stat_subs[i], p->muted);
    }
    for (uint32_t i = 0; i < HMI_ENERGY_DAYS; ++i) {
        set_txt_c(s_eng_bar_vals[i], p->sub);
        set_txt_c(s_eng_bar_days[i], (i == HMI_ENERGY_DAYS - 1U) ? p->val_kwh : p->muted);
    }

    /* Wi-Fi overlay panel */
    style_box(s_wifi_panel, p->bg, p->bg, 0, 0);
    set_txt_c(s_wifi_title, p->text);
    set_txt_c(s_wifi_hint, p->muted);
    style_box(s_wifi_ssid, p->card, p->border, 2, 5);
    lv_obj_set_style_pad_left(s_wifi_ssid, 6, LV_PART_MAIN);
    lv_obj_set_style_pad_top(s_wifi_ssid, 3, LV_PART_MAIN);
    set_txt_c(s_wifi_ssid, p->text);
    lv_obj_set_style_text_color(s_wifi_ssid, p->muted, LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_border_color(s_wifi_ssid, p->green, LV_PART_CURSOR | LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(s_wifi_ssid, 2, LV_PART_CURSOR | LV_STATE_FOCUSED);
    style_box(s_wifi_password, p->card, p->border, 2, 5);
    lv_obj_set_style_pad_left(s_wifi_password, 6, LV_PART_MAIN);
    lv_obj_set_style_pad_top(s_wifi_password, 3, LV_PART_MAIN);
    set_txt_c(s_wifi_password, p->text);
    lv_obj_set_style_text_color(s_wifi_password, p->muted, LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_border_color(s_wifi_password, p->green, LV_PART_CURSOR | LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(s_wifi_password, 2, LV_PART_CURSOR | LV_STATE_FOCUSED);
    style_outline_btn(s_wifi_scan_btn, p->amber_bg, p->amber, p->amber);
    style_outline_btn(s_wifi_eye_btn, p->btn_bg, p->btn_border, p->text);

    /* Custom large 3-page buttonmatrix keyboard */
    style_box(s_wifi_keyboard, p->topbar, p->border, 0, 0);
    lv_obj_set_style_border_side(s_wifi_keyboard, LV_BORDER_SIDE_TOP, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_wifi_keyboard, 1, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_wifi_keyboard, 3, LV_PART_MAIN);
    lv_obj_set_style_pad_row(s_wifi_keyboard, 3, LV_PART_MAIN);
    lv_obj_set_style_pad_column(s_wifi_keyboard, 3, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_wifi_keyboard, p->card2, LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(s_wifi_keyboard, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_border_color(s_wifi_keyboard, p->border, LV_PART_ITEMS);
    lv_obj_set_style_border_opa(s_wifi_keyboard, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_border_width(s_wifi_keyboard, 1, LV_PART_ITEMS);
    lv_obj_set_style_radius(s_wifi_keyboard, 5, LV_PART_ITEMS);
    lv_obj_set_style_text_color(s_wifi_keyboard, p->text, LV_PART_ITEMS);
    lv_obj_set_style_text_opa(s_wifi_keyboard, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_text_font(s_wifi_keyboard, &lv_font_montserrat_16, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(s_wifi_keyboard, p->btn_bg, LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_border_color(s_wifi_keyboard, p->amber, LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_border_width(s_wifi_keyboard, 2, LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(s_wifi_keyboard, p->amber, LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(s_wifi_keyboard, p->primary, LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_text_color(s_wifi_keyboard, lv_color_white(), LV_PART_ITEMS | LV_STATE_PRESSED);

    style_solid_btn(s_wifi_save_btn, p->green, model.dark_theme ? lv_color_black() : lv_color_white());
    style_outline_btn(s_wifi_cancel_btn, p->red_bg, p->red, p->red);

    /* Wi-Fi scan popup */
    style_box(s_scan_panel, p->topbar, p->border, 2, 6);
    set_txt_c(s_scan_title, p->text);
    style_outline_btn(s_scan_close_btn, p->red_bg, p->red, p->red);
    set_txt_c(s_scan_empty_lbl, p->muted);
    for (uint32_t i = 0; i < HMI_WIFI_SCAN_MAX; ++i) {
        style_outline_btn(s_scan_btns[i], p->card, p->divider, p->text);
    }
}

/* =========================================================================
 * Navigation & Action Callbacks
 * ========================================================================= */
static void node_edit_load_from_model(const hmi_model_t *model, bool force)
{
    if (model == NULL) return;
    if (force || !s_edit_dirty || s_edit_node != s_active_node) {
        s_edit_lim = model->nodes[s_active_node].limits;
        s_edit_node = s_active_node;
        if (force) s_edit_dirty = false;
    }
}

static void open_home_cb(lv_event_t *event)
{
    (void)event;
    node_flush_pending_commit();
    s_edit_dirty = false;
    s_save_state = 0U;
    home_refresh();
    lv_screen_load_anim(s_home, LV_SCR_LOAD_ANIM_MOVE_RIGHT, 120, 0, false);
}

static void open_detail_cb(lv_event_t *event)
{
    s_active_node = (uint8_t)(intptr_t)lv_event_get_user_data(event);
    detail_refresh();
    lv_screen_load_anim(s_detail, LV_SCR_LOAD_ANIM_MOVE_LEFT, 120, 0, false);
}

static void open_gw_info_cb(lv_event_t *event)
{
    (void)event;
    gw_info_refresh();
    lv_screen_load_anim(s_gw_info, LV_SCR_LOAD_ANIM_MOVE_LEFT, 120, 0, false);
}

static void open_gw_info_back_cb(lv_event_t *event)
{
    (void)event;
    gw_info_refresh();
    lv_screen_load_anim(s_gw_info, LV_SCR_LOAD_ANIM_MOVE_RIGHT, 120, 0, false);
}

static void open_gw_set_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    s_edit_gw_lim = model.gw_env.limits;
    s_gw_saved_flash = false;
    gw_set_refresh();
    lv_screen_load_anim(s_gw_set, LV_SCR_LOAD_ANIM_MOVE_LEFT, 120, 0, false);
}

static void open_alarm_log_cb(lv_event_t *event)
{
    (void)event;
    lv_obj_t *cur = lv_screen_active();
    s_log_prev_screen = (cur != NULL && cur != s_alarm_log) ? cur : s_home;
    alarm_log_refresh();
    lv_obj_scroll_to_y(s_log_list, 0, LV_ANIM_OFF);
    lv_screen_load_anim(s_alarm_log, LV_SCR_LOAD_ANIM_MOVE_LEFT, 120, 0, false);
}

static void alarm_log_back_cb(lv_event_t *event)
{
    (void)event;
    lv_obj_t *dst = (s_log_prev_screen != NULL) ? s_log_prev_screen : s_home;
    if (dst == s_detail) detail_refresh();
    else home_refresh();
    lv_screen_load_anim(dst, LV_SCR_LOAD_ANIM_MOVE_RIGHT, 120, 0, false);
}

static void alarm_log_clear_cb(lv_event_t *event)
{
    (void)event;
    s_log_page = 0U;
    hmi_model_clear_alarm_log();
    (void)hmi_proto_send_alarm_clear(0U);
    alarm_log_refresh();
}

static void alarm_log_prev_cb(lv_event_t *event)
{
    (void)event;
    if (s_log_page > 0U) {
        s_log_page--;
        alarm_log_refresh();
    }
}

static void alarm_log_next_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const uint8_t pages = (model.alarm_log_count == 0U)
                              ? 1U
                              : (uint8_t)((model.alarm_log_count + UI_LOG_PAGE_ROWS - 1U) / UI_LOG_PAGE_ROWS);
    if ((uint8_t)(s_log_page + 1U) < pages) {
        s_log_page++;
        alarm_log_refresh();
    }
}

static void alarm_log_gesture_cb(lv_event_t *event)
{
    (void)event;
    lv_indev_t *indev = lv_indev_active();
    if (indev == NULL) return;
    const lv_dir_t dir = lv_indev_get_gesture_dir(indev);
    if (dir == LV_DIR_TOP || dir == LV_DIR_LEFT) {
        alarm_log_next_cb(NULL);
    } else if (dir == LV_DIR_BOTTOM || dir == LV_DIR_RIGHT) {
        alarm_log_prev_cb(NULL);
    }
}

static void open_energy_cb(lv_event_t *event)
{
    (void)event;
    energy_refresh();
    lv_screen_load(s_energy);
}

static void energy_src_cycle_cb(lv_event_t *event)
{
    (void)event;
    s_eng_src = (uint8_t)((s_eng_src + 1U) % (HMI_NODE_COUNT + 1U));
    energy_refresh();
}

static void open_node_set_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    node_edit_load_from_model(&model, true);
    s_node_set_page = 0U;
    s_save_state = 0U;
    s_seen_ack_cnt = model.last_ack.counter;
    node_set_refresh();
    lv_screen_load_anim(s_node_set, LV_SCR_LOAD_ANIM_MOVE_LEFT, 120, 0, false);
}

static void open_node_lamp_set_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    node_edit_load_from_model(&model, true);
    s_node_set_page = 1U;
    s_save_state = 0U;
    s_seen_ack_cnt = model.last_ack.counter;
    node_set_refresh();
    lv_screen_load_anim(s_node_set, LV_SCR_LOAD_ANIM_MOVE_LEFT, 120, 0, false);
}

static void open_net_set_cb(lv_event_t *event)
{
    (void)event;
    net_set_refresh();
    lv_screen_load_anim(s_net_set, LV_SCR_LOAD_ANIM_MOVE_LEFT, 120, 0, false);
}

static void theme_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    hmi_model_set_dark_theme(!model.dark_theme);
    apply_theme(true);
    home_refresh();
}

static void send_net_command(hmi_net_mode_t mode, bool mqtt, bool buzzer,
                             hmi_net_action_t action)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    if (!model.demo_mode) {
        esp_err_t err = hmi_proto_send_netset(mode, mqtt, buzzer, action);
        if (err != ESP_OK) {
            report_send_error("NETSET", err);
            return;
        }
    }
    hmi_model_set_local_net(mode, mqtt, buzzer, action, lv_tick_get());
}

static void get_buzzer_state(const hmi_model_t *model,
                             bool *gw_on, bool *node_on,
                             bool *gw_sounding, bool *node_sounding)
{
    bool g_on = false;
    bool n_on = false;
    bool any_al = false;
    bool n_snd = false;
    if (model != NULL) {
        g_on = model->net.gw_buzzer_en;
        for (uint8_t i = 0; i < HMI_NODE_COUNT; ++i) {
            const hmi_node_t *nd = &model->nodes[i];
            if (nd->provisioned && nd->limits.buzzer_node != 0U) {
                n_on = true;
            }
            if (nd->state == HMI_NODE_ALARM) {
                any_al = true;
                if (nd->limits.buzzer_node != 0U) {
                    n_snd = true;
                }
            }
        }
    }
    if (gw_on != NULL) *gw_on = g_on;
    if (node_on != NULL) *node_on = n_on;
    if (gw_sounding != NULL) *gw_sounding = (g_on && any_al);
    if (node_sounding != NULL) *node_sounding = n_snd;
}

static void mute_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    bool gw_on = false;
    bool node_on = false;
    get_buzzer_state(&model, &gw_on, &node_on, NULL, NULL);
    const bool any_on = (gw_on || node_on);
    const bool next_bz = !any_on;
    send_net_command(model.net.mode, model.net.mqtt_en, next_bz,
                     next_bz ? HMI_NET_ACTION_APPLY : HMI_NET_ACTION_MUTE_BUZZER);
    if (lv_screen_active() == s_home) home_refresh();
    else if (lv_screen_active() == s_net_set) net_set_refresh();
}

/* =========================================================================
 * Custom Large 3-Page Virtual Keyboard (abc / ABC / 123) for 320x240 TFT
 * ========================================================================= */
typedef enum {
    KB_MODE_LOWER = 0,
    KB_MODE_UPPER = 1,
    KB_MODE_NUM   = 2,
} kb_mode_t;

static const char *const s_kb_map_lower[] = {
    "q", "w", "e", "r", "t", "y", "u", "i", "o", "\n",
    "p", "a", "s", "d", "f", "g", "h", "j", "k", "\n",
    "l", "z", "x", "c", "v", "b", "n", "m", "\n",
    "ABC", "123", "SPACE", "DEL", "OK", ""
};

static const char *const s_kb_map_upper[] = {
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "\n",
    "P", "A", "S", "D", "F", "G", "H", "J", "K", "\n",
    "L", "Z", "X", "C", "V", "B", "N", "M", "\n",
    "abc", "123", "SPACE", "DEL", "OK", ""
};

static const char *const s_kb_map_num[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "@", "#", "$", "%", "&", "-", "_", ".", "/", "\n",
    "!", "?", "+", "=", "(", ")", ":", ";", "~", "\n",
    "abc", "ABC", "SPACE", "DEL", "OK", ""
};

#define KB_KEY   (LV_BUTTONMATRIX_CTRL_WIDTH_1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT)
#define KB_ACT   (LV_BUTTONMATRIX_CTRL_WIDTH_2 | LV_BUTTONMATRIX_CTRL_CHECKED | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT)
#define KB_SPC   (LV_BUTTONMATRIX_CTRL_WIDTH_3 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT)
#define KB_DEL   (LV_BUTTONMATRIX_CTRL_WIDTH_2 | LV_BUTTONMATRIX_CTRL_CHECKED | LV_BUTTONMATRIX_CTRL_CLICK_TRIG)

static const lv_buttonmatrix_ctrl_t s_kb_ctrl_alpha[31] = {
    KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY,
    KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY,
    KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY,
    KB_ACT, KB_ACT, KB_SPC, KB_DEL, KB_ACT
};

static const lv_buttonmatrix_ctrl_t s_kb_ctrl_num[33] = {
    KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY,
    KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY,
    KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY, KB_KEY,
    KB_ACT, KB_ACT, KB_SPC, KB_DEL, KB_ACT
};

static void wifi_set_kb_mode(kb_mode_t mode)
{
    if (mode == KB_MODE_UPPER) {
        lv_buttonmatrix_set_map(s_wifi_keyboard, s_kb_map_upper);
        lv_buttonmatrix_set_ctrl_map(s_wifi_keyboard, s_kb_ctrl_alpha);
        lv_label_set_text(s_wifi_hint, "CHỮ IN HOA");
    } else if (mode == KB_MODE_NUM) {
        lv_buttonmatrix_set_map(s_wifi_keyboard, s_kb_map_num);
        lv_buttonmatrix_set_ctrl_map(s_wifi_keyboard, s_kb_ctrl_num);
        lv_label_set_text(s_wifi_hint, "SỐ & KÝ TỰ");
    } else {
        lv_buttonmatrix_set_map(s_wifi_keyboard, s_kb_map_lower);
        lv_buttonmatrix_set_ctrl_map(s_wifi_keyboard, s_kb_ctrl_alpha);
        lv_label_set_text(s_wifi_hint, "Chữ thường");
    }
}

static void wifi_set_active_ta(lv_obj_t *ta)
{
    if (ta == NULL) return;
    s_wifi_active_ta = ta;
    lv_obj_t *other = (ta == s_wifi_ssid) ? s_wifi_password : s_wifi_ssid;
    lv_obj_add_state(ta, LV_STATE_FOCUSED);
    lv_obj_remove_state(other, LV_STATE_FOCUSED);
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const ui_palette_t *p = ui_theme_palette(model.dark_theme);
    lv_obj_set_style_border_color(s_wifi_ssid, (ta == s_wifi_ssid) ? p->green : p->divider, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_wifi_password, (ta == s_wifi_password) ? p->green : p->divider, LV_PART_MAIN);
}

static void wifi_scan_refresh(void)
{
    hmi_wifi_scan_t sc;
    hmi_model_get_wifi_scan(&sc);

    if (sc.scanning) {
        lv_label_set_text(s_wifi_hint, "Đang quét Wi-Fi...");
        lv_label_set_text(s_scan_empty_lbl, "Đang quét từ Gateway...\n(Chờ 2-3 giây)");
        lv_obj_set_hidden(s_scan_empty_lbl, false);
        for (uint32_t i = 0; i < HMI_WIFI_SCAN_MAX; ++i) {
            lv_obj_set_hidden(s_scan_btns[i], true);
        }
        return;
    }

    if (sc.count == 0U) {
        lv_label_set_text(s_wifi_hint, "Nhập tay hoặc bấm QUÉT");
        lv_label_set_text(s_scan_empty_lbl, "Chưa thấy Wi-Fi\n(Kiểm tra UART2 -> GW)");
        lv_obj_set_hidden(s_scan_empty_lbl, false);
        for (uint32_t i = 0; i < HMI_WIFI_SCAN_MAX; ++i) {
            lv_obj_set_hidden(s_scan_btns[i], true);
        }
        return;
    }

    char htxt[40];
    snprintf(htxt, sizeof(htxt), "Tìm thấy %u mạng", (unsigned)sc.count);
    lv_label_set_text(s_wifi_hint, htxt);
    lv_obj_set_hidden(s_scan_empty_lbl, true);
    for (uint32_t i = 0; i < HMI_WIFI_SCAN_MAX; ++i) {
        if (i < sc.count) {
            strlcpy(s_scan_ssids[i], sc.aps[i].ssid, sizeof(s_scan_ssids[i]));
            char row[56];
            snprintf(row, sizeof(row), "%s (%ddBm)", sc.aps[i].ssid, (int)sc.aps[i].rssi);
            lv_label_set_text(lv_obj_get_child(s_scan_btns[i], 0), row);
            lv_obj_set_hidden(s_scan_btns[i], false);
        } else {
            s_scan_ssids[i][0] = '\0';
            lv_obj_set_hidden(s_scan_btns[i], true);
        }
    }
}

static void open_wifi_panel_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const bool has_ssid = (strcmp(model.net.ssid, "--") != 0 && model.net.ssid[0] != '\0');
    lv_textarea_set_text(s_wifi_ssid, has_ssid ? model.net.ssid : "");
    lv_textarea_set_text(s_wifi_password, "");
    s_wifi_show_pass = true;
    lv_textarea_set_password_mode(s_wifi_password, false);
    lv_label_set_text(s_wifi_eye_lbl, "ẨN");
    wifi_set_kb_mode(KB_MODE_LOWER);
    lv_obj_set_hidden(s_scan_panel, true);
    lv_obj_set_hidden(s_wifi_panel, false);
    lv_obj_move_foreground(s_wifi_panel);
    wifi_set_active_ta(has_ssid ? s_wifi_password : s_wifi_ssid);
}

static void close_wifi_panel_cb(lv_event_t *event)
{
    (void)event;
    lv_obj_set_hidden(s_scan_panel, true);
    lv_obj_set_hidden(s_wifi_panel, true);
}

static void wifi_textarea_focus_cb(lv_event_t *event)
{
    lv_obj_t *textarea = lv_event_get_target(event);
    if (s_wifi_active_ta != textarea) {
        wifi_set_active_ta(textarea);
    }
}

static void wifi_eye_cb(lv_event_t *event)
{
    (void)event;
    s_wifi_show_pass = !s_wifi_show_pass;
    lv_textarea_set_password_mode(s_wifi_password, !s_wifi_show_pass);
    lv_label_set_text(s_wifi_eye_lbl, s_wifi_show_pass ? "ẨN" : "HIỆN");
}

static void wifi_scan_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    hmi_model_begin_wifi_scan(model.demo_mode);
    if (!model.demo_mode) {
        report_send_error("WIFISCAN", hmi_proto_send_wifiscan());
    }
    wifi_scan_refresh();
    lv_obj_set_hidden(s_scan_panel, false);
    lv_obj_move_foreground(s_scan_panel);
}

static void wifi_scan_close_cb(lv_event_t *event)
{
    (void)event;
    lv_obj_set_hidden(s_scan_panel, true);
}

static void wifi_pick_ap_cb(lv_event_t *event)
{
    const uint32_t idx = (uint32_t)(intptr_t)lv_event_get_user_data(event);
    if (idx < HMI_WIFI_SCAN_MAX && s_scan_ssids[idx][0] != '\0') {
        lv_textarea_set_text(s_wifi_ssid, s_scan_ssids[idx]);
        lv_obj_set_hidden(s_scan_panel, true);
        lv_label_set_text(s_wifi_hint, "Nhập mật khẩu rồi OK");
        wifi_set_active_ta(s_wifi_password);
    }
}

static void wifi_save_cb(lv_event_t *event)
{
    (void)event;
    const char *ssid = lv_textarea_get_text(s_wifi_ssid);
    const char *password = lv_textarea_get_text(s_wifi_password);
    if (ssid == NULL || ssid[0] == '\0') {
        lv_label_set_text(s_wifi_hint, "Chưa nhập tên Wi-Fi!");
        wifi_set_active_ta(s_wifi_ssid);
        ESP_LOGW(TAG, "Wi-Fi SSID is required");
        return;
    }
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    if (!model.demo_mode) {
        esp_err_t err = hmi_proto_send_wifiset(ssid, password);
        if (err != ESP_OK) {
            report_send_error("WIFISET", err);
            lv_label_set_text(s_wifi_hint, "Lỗi gửi UART2!");
            return;
        }
    }
    hmi_model_set_local_wifi_ssid(ssid);
    lv_obj_set_hidden(s_scan_panel, true);
    lv_obj_set_hidden(s_wifi_panel, true);
}

static void wifi_kb_event_cb(lv_event_t *event)
{
    lv_obj_t *kb = lv_event_get_target(event);
    const uint32_t btn_id = lv_buttonmatrix_get_selected_button(kb);
    if (btn_id == LV_BUTTONMATRIX_BUTTON_NONE) return;
    const char *txt = lv_buttonmatrix_get_button_text(kb, btn_id);
    if (txt == NULL || txt[0] == '\0') return;

    if (strcmp(txt, "ABC") == 0) {
        wifi_set_kb_mode(KB_MODE_UPPER);
    } else if (strcmp(txt, "abc") == 0) {
        wifi_set_kb_mode(KB_MODE_LOWER);
    } else if (strcmp(txt, "123") == 0) {
        wifi_set_kb_mode(KB_MODE_NUM);
    } else if (strcmp(txt, "DEL") == 0) {
        if (s_wifi_active_ta != NULL) lv_textarea_delete_char(s_wifi_active_ta);
    } else if (strcmp(txt, "SPACE") == 0) {
        if (s_wifi_active_ta != NULL) lv_textarea_add_char(s_wifi_active_ta, ' ');
    } else if (strcmp(txt, "OK") == 0) {
        if (s_wifi_active_ta == s_wifi_ssid) {
            wifi_set_active_ta(s_wifi_password);
            lv_label_set_text(s_wifi_hint, "Nhập mật khẩu rồi OK");
        } else {
            wifi_save_cb(event);
        }
    } else {
        if (s_wifi_active_ta != NULL) lv_textarea_add_text(s_wifi_active_ta, txt);
    }
}

static void net_mode_cb(lv_event_t *event)
{
    const hmi_net_mode_t mode = (hmi_net_mode_t)(intptr_t)lv_event_get_user_data(event);
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    send_net_command(mode, model.net.mqtt_en, model.net.gw_buzzer_en,
                     HMI_NET_ACTION_APPLY);
}

static void mqtt_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    send_net_command(model.net.mode, !model.net.mqtt_en, model.net.gw_buzzer_en,
                     HMI_NET_ACTION_APPLY);
}

static void reconnect_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    send_net_command(model.net.mode, model.net.mqtt_en, model.net.gw_buzzer_en,
                     HMI_NET_ACTION_RECONNECT_WIFI);
}

static void demo_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    hmi_model_set_demo_mode(!model.demo_mode, lv_tick_get());
}

static void brightness_slider_cb(lv_event_t *event)
{
    lv_obj_t *sl = lv_event_get_target_obj(event);
    int32_t val = lv_slider_get_value(sl);
    if (val < 10) val = 10;
    if (val > 100) val = 100;
    s_screen_dimmed = false;
    bsp_lcd_set_brightness((uint8_t)val);
    if (s_net_bl_val_lbl != NULL) {
        char buf[8];
        snprintf(buf, sizeof(buf), "%ld%%", (long)val);
        lv_label_set_text(s_net_bl_val_lbl, buf);
    }
}

static void brightness_release_cb(lv_event_t *event)
{
    lv_obj_t *sl = lv_event_get_target_obj(event);
    int32_t val = lv_slider_get_value(sl);
    if (val < 10) val = 10;
    if (val > 100) val = 100;
    s_screen_dimmed = false;
    bsp_lcd_set_brightness((uint8_t)val);
    hmi_model_set_brightness((uint8_t)val);
}

#define CAL_MARGIN_X  20
#define CAL_MARGIN_Y  20

static void cal_update_target(void)
{
    static const int32_t pts[4][2] = {
        {CAL_MARGIN_X,       CAL_MARGIN_Y},
        {319 - CAL_MARGIN_X, CAL_MARGIN_Y},
        {319 - CAL_MARGIN_X, 239 - CAL_MARGIN_Y},
        {CAL_MARGIN_X,       239 - CAL_MARGIN_Y},
    };
    static const char *labels[4] = {
        "HIỆU CHUẨN CẢM ỨNG (1/4)\nChạm giữ dấu + TRÊN - TRÁI",
        "HIỆU CHUẨN CẢM ỨNG (2/4)\nChạm giữ dấu + TRÊN - PHẢI",
        "HIỆU CHUẨN CẢM ỨNG (3/4)\nChạm giữ dấu + DƯỚI - PHẢI",
        "HIỆU CHUẨN CẢM ỨNG (4/4)\nChạm giữ dấu + DƯỚI - TRÁI",
    };
    const int32_t tx = pts[s_cal_step][0];
    const int32_t ty = pts[s_cal_step][1];
    lv_obj_set_pos(s_cal_cross_h, tx - 12, ty - 2);
    lv_obj_set_pos(s_cal_cross_v, tx - 2, ty - 12);
    lv_obj_set_pos(s_cal_dot, tx - 3, ty - 3);
    lv_obj_set_hidden(s_cal_cross_h, false);
    lv_obj_set_hidden(s_cal_cross_v, false);
    lv_obj_set_hidden(s_cal_dot, false);
    lv_label_set_text(s_cal_msg, labels[s_cal_step]);
    set_txt_c(s_cal_msg, lv_color_white());
}

static void cal_finish(void)
{
    if (s_cal_timer != NULL) {
        lv_timer_delete(s_cal_timer);
        s_cal_timer = NULL;
    }
    lv_obj_set_hidden(s_cal_panel, true);
    bsp_touch_set_raw_capture(false);
}

static void cal_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    if (s_cal_done_ticks > 0U) {
        if (--s_cal_done_ticks == 0U) {
            cal_finish();
        }
        return;
    }

    uint16_t rx = 0U, ry = 0U, z1 = 0U;
    const bool pressed = bsp_touch_read_raw_point(&rx, &ry, &z1);

    if (s_cal_wait_release) {
        if (!pressed) {
            s_cal_wait_release = false;
            s_cal_hits = 0U;
            s_cal_acc_x = 0U;
            s_cal_acc_y = 0U;
        }
        return;
    }

    if (!pressed) {
        s_cal_hits = 0U;
        s_cal_acc_x = 0U;
        s_cal_acc_y = 0U;
        return;
    }

    s_cal_acc_x += rx;
    s_cal_acc_y += ry;
    s_cal_hits++;

    char info[48];
    snprintf(info, sizeof(info), "RAW: %u, %u (Z=%u)", (unsigned)rx, (unsigned)ry, (unsigned)z1);
    lv_label_set_text(s_cal_sub, info);

    if (s_cal_hits < 2U) {
        return;
    }

    s_cal_rx[s_cal_step] = (uint16_t)(s_cal_acc_x / s_cal_hits);
    s_cal_ry[s_cal_step] = (uint16_t)(s_cal_acc_y / s_cal_hits);
    s_cal_step++;
    s_cal_wait_release = true;

    if (s_cal_step < 4U) {
        cal_update_target();
        return;
    }

    lv_obj_set_hidden(s_cal_cross_h, true);
    lv_obj_set_hidden(s_cal_cross_v, true);
    lv_obj_set_hidden(s_cal_dot, true);
    if (bsp_touch_apply_4pt_cal(s_cal_rx, s_cal_ry, CAL_MARGIN_X, CAL_MARGIN_Y) == ESP_OK) {
        lv_label_set_text(s_cal_msg, "ĐÃ LƯU HIỆU CHUẨN!\nCảm ứng đã sẵn sàng");
        set_txt_c(s_cal_msg, lv_color_hex(0x00FF88));
        s_cal_done_ticks = 30U; /* ~750 ms */
    } else {
        lv_label_set_text(s_cal_msg, "LỖI ĐO 4 GÓC - THỬ LẠI!");
        set_txt_c(s_cal_msg, lv_color_hex(0xFF3355));
        s_cal_step = 0U;
        s_cal_wait_release = true;
        cal_update_target();
    }
}

static void start_touch_cal(bool wait_release)
{
    s_cal_step = 0U;
    s_cal_hits = 0U;
    s_cal_done_ticks = 0U;
    s_cal_wait_release = wait_release;
    s_cal_acc_x = 0U;
    s_cal_acc_y = 0U;
    bsp_touch_set_raw_capture(true);
    lv_label_set_text(s_cal_sub, "Chạm lần lượt 4 góc dấu +");
    cal_update_target();
    lv_obj_set_hidden(s_cal_panel, false);
    lv_obj_move_foreground(s_cal_panel);
    if (s_cal_timer == NULL) {
        s_cal_timer = lv_timer_create(cal_timer_cb, 25, NULL);
    }
}

static void open_touch_cal_cb(lv_event_t *event)
{
    (void)event;
    start_touch_cal(true);
}

static void node_cancel_auto_commit(void)
{
    if (s_auto_commit_timer != NULL) {
        lv_timer_delete(s_auto_commit_timer);
        s_auto_commit_timer = NULL;
    }
}

static void node_auto_commit_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    node_cancel_auto_commit();
    if (s_edit_dirty) {
        node_commit_limits();
    }
}

static void node_schedule_auto_commit(void)
{
    if (s_auto_commit_timer == NULL) {
        s_auto_commit_timer = lv_timer_create(node_auto_commit_timer_cb, 450U, NULL);
    } else {
        lv_timer_reset(s_auto_commit_timer);
    }
}

static void node_flush_pending_commit(void)
{
    if (s_auto_commit_timer != NULL && s_edit_dirty) {
        node_cancel_auto_commit();
        node_commit_limits();
    } else {
        node_cancel_auto_commit();
    }
    relay_flush_pending_commit();
}

static void node_step_cb(lv_event_t *event)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    node_edit_load_from_model(&model, false);
    const intptr_t value = (intptr_t)lv_event_get_user_data(event);
    switch ((int32_t)value) {
    case -1001: s_edit_lim.period_s = s_edit_lim.period_s > 1U ? s_edit_lim.period_s - 1U : 1U; break;
    case  1001: s_edit_lim.period_s = s_edit_lim.period_s < 3600U ? s_edit_lim.period_s + 1U : 3600U; break;
    case  -250: s_edit_lim.volt_max = s_edit_lim.volt_max > 200U ? s_edit_lim.volt_max - 5U : 200U; break;
    case   250: s_edit_lim.volt_max = s_edit_lim.volt_max < 300U ? s_edit_lim.volt_max + 5U : 300U; break;
    case   -10: s_edit_lim.amp_max_x10 = s_edit_lim.amp_max_x10 > 5U ? s_edit_lim.amp_max_x10 - 5U : 5U; break;
    case    10: s_edit_lim.amp_max_x10 = s_edit_lim.amp_max_x10 < 300U ? s_edit_lim.amp_max_x10 + 5U : 300U; break;
    case   -50: s_edit_lim.watt_max = s_edit_lim.watt_max > 100U ? s_edit_lim.watt_max - 50U : 100U; break;
    case    50: s_edit_lim.watt_max = s_edit_lim.watt_max < 6000U ? s_edit_lim.watt_max + 50U : 6000U; break;
    case    -1: s_edit_lim.temp_max = s_edit_lim.temp_max > 20U ? s_edit_lim.temp_max - 1U : 20U; break;
    case     1: s_edit_lim.temp_max = s_edit_lim.temp_max < 100U ? s_edit_lim.temp_max + 1U : 100U; break;
    case   -85: s_edit_lim.hum_max = s_edit_lim.hum_max > 30U ? s_edit_lim.hum_max - 5U : 30U; break;
    case    85: s_edit_lim.hum_max = s_edit_lim.hum_max < 100U ? s_edit_lim.hum_max + 5U : 100U; break;
    default: break;
    }
    hmi_limits_clamp(&s_edit_lim);
    s_edit_dirty = true;
    s_save_state = 0U;
    node_set_refresh();
    /* Tu dong luu & dong bo sang Gateway + Node + Web sau 450ms ngung bam +/- */
    node_schedule_auto_commit();
}

static void node_commit_limits(void)
{
    node_cancel_auto_commit();
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    if (s_edit_node != s_active_node) {
        node_edit_load_from_model(&model, true);
    }
    hmi_limits_clamp(&s_edit_lim);
    s_edit_dirty = false;
    hmi_model_set_local_limits(s_active_node + 1U, &s_edit_lim, lv_tick_get());
    if (!model.demo_mode) {
        esp_err_t err = hmi_proto_send_set(s_active_node + 1U, &s_edit_lim);
        if (err != ESP_OK) {
            report_send_error("SET", err);
            s_save_state = 4U;
        } else {
            s_save_state = 1U;
        }
    } else {
        s_save_state = 3U;
    }
    s_save_ts_ms = lv_tick_get();
    node_set_refresh();
}

static void node_enable_cb(lv_event_t *event)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    node_edit_load_from_model(&model, false);
    const uint8_t mask = (uint8_t)(intptr_t)lv_event_get_user_data(event);
    s_edit_lim.en_mask ^= mask;
    /* Gui ngay xuong Gateway + Node + Web giong nhu nut BAT/TAT tren Web */
    node_commit_limits();
}

static void node_buzzer_cb(lv_event_t *event)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    node_edit_load_from_model(&model, false);
    const bool is_node_btn = ((intptr_t)lv_event_get_user_data(event) == 0);
    if (is_node_btn) {
        s_edit_lim.buzzer_node = !s_edit_lim.buzzer_node;
    } else {
        s_edit_lim.buzzer_gw = !s_edit_lim.buzzer_gw;
    }
    /* Luon gui ngay xuong Gateway & Node khi bam bat/tat coi (khong de bi ghi de mat thao tac) */
    node_commit_limits();
}

static void relay_commit(const hmi_relay_t *r);

static void node_save_cb(lv_event_t *event)
{
    (void)event;
    if (s_node_set_page == 1U) {
        hmi_model_t model;
        hmi_model_get_snapshot(&model);
        hmi_relay_t r = model.nodes[s_active_node].relay;
        relay_commit(&r);
        if (s_edit_dirty) {
            node_commit_limits();
        }
    } else {
        node_commit_limits();
    }
}

static void node_restore_cb(lv_event_t *event)
{
    (void)event;
    if (s_node_set_page == 1U) {
        hmi_relay_t r;
        hmi_relay_defaults((uint8_t)(s_active_node + 1U), &r);
        relay_commit(&r);
    } else {
        hmi_limits_defaults(&s_edit_lim);
        s_edit_node = s_active_node;
        /* Khoi phuc mac dinh va gui luon xuong Gateway + Node (dong nhat voi Node-RED) */
        node_commit_limits();
    }
}

static void node_set_prev_page_cb(lv_event_t *event)
{
    (void)event;
    if (s_node_set_page > 0U) {
        relay_flush_pending_commit();
        s_node_set_page = 0U;
        node_set_refresh();
    }
}

static void node_set_next_page_cb(lv_event_t *event)
{
    (void)event;
    if (s_node_set_page == 0U) {
        node_flush_pending_commit();
        s_node_set_page = 1U;
        node_set_refresh();
    }
}

static void node_set_gesture_cb(lv_event_t *event)
{
    (void)event;
    lv_indev_t *indev = lv_indev_active();
    if (indev == NULL) return;
    const lv_dir_t dir = lv_indev_get_gesture_dir(indev);
    if (dir == LV_DIR_LEFT && s_node_set_page == 0U) {
        node_flush_pending_commit();
        s_node_set_page = 1U;
        node_set_refresh();
    } else if (dir == LV_DIR_RIGHT && s_node_set_page == 1U) {
        relay_flush_pending_commit();
        s_node_set_page = 0U;
        node_set_refresh();
    }
}

static void node_prev_cb(lv_event_t *event)
{
    (void)event;
    if (lv_screen_active() == s_node_set) {
        node_flush_pending_commit();
    }
    s_active_node = (uint8_t)((s_active_node + HMI_NODE_COUNT - 1U) % HMI_NODE_COUNT);
    if (lv_screen_active() == s_detail) {
        detail_refresh();
    } else {
        hmi_model_t model;
        hmi_model_get_snapshot(&model);
        node_edit_load_from_model(&model, true);
        s_save_state = 0U;
        node_set_refresh();
    }
}

static void node_next_cb(lv_event_t *event)
{
    (void)event;
    if (lv_screen_active() == s_node_set) {
        node_flush_pending_commit();
    }
    s_active_node = (uint8_t)((s_active_node + 1U) % HMI_NODE_COUNT);
    if (lv_screen_active() == s_detail) {
        detail_refresh();
    } else {
        hmi_model_t model;
        hmi_model_get_snapshot(&model);
        node_edit_load_from_model(&model, true);
        s_save_state = 0U;
        node_set_refresh();
    }
}

static void gw_commit_limits(void)
{
    hmi_gw_limits_clamp(&s_edit_gw_lim);
    hmi_model_set_gw_limits(&s_edit_gw_lim);
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    if (!model.demo_mode) {
        esp_err_t err = hmi_proto_send_gwset(&s_edit_gw_lim);
        if (err != ESP_OK) {
            report_send_error("GWSET", err);
        }
    }
    s_gw_saved_flash = true;
    s_gw_save_ts_ms = lv_tick_get();
    gw_set_refresh();
}

static void gw_set_step_cb(lv_event_t *event)
{
    const intptr_t code = (intptr_t)lv_event_get_user_data(event);
    const int32_t dir = (code < 0) ? -1 : 1;
    const int32_t field = (code < 0) ? (int32_t)(-code) : (int32_t)code;
    if (field == 1) {
        int32_t v = (int32_t)s_edit_gw_lim.period_s + dir;
        if (v < 2) v = 2;
        if (v > 60) v = 60;
        s_edit_gw_lim.period_s = (uint16_t)v;
    } else if (field == 2) {
        int32_t v = (int32_t)s_edit_gw_lim.temp_max + dir;
        if (v < 20) v = 20;
        if (v > 100) v = 100;
        s_edit_gw_lim.temp_max = (uint16_t)v;
    } else if (field == 3) {
        int32_t v = (int32_t)s_edit_gw_lim.hum_max + dir * 5;
        if (v < 30) v = 30;
        if (v > 100) v = 100;
        s_edit_gw_lim.hum_max = (uint16_t)v;
    }
    gw_commit_limits();
}

static void gw_set_en_cb(lv_event_t *event)
{
    const uint8_t mask = (uint8_t)(intptr_t)lv_event_get_user_data(event);
    s_edit_gw_lim.en_mask ^= mask;
    gw_commit_limits();
}

static void gw_set_save_cb(lv_event_t *event)
{
    (void)event;
    gw_commit_limits();
}

static void gw_set_rst_cb(lv_event_t *event)
{
    (void)event;
    hmi_gw_limits_defaults(&s_edit_gw_lim);
    gw_commit_limits();
}

static void gw_set_bz_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const bool next_bz = !model.net.gw_buzzer_en;
    send_net_command(model.net.mode, model.net.mqtt_en, next_bz,
                     next_bz ? HMI_NET_ACTION_APPLY : HMI_NET_ACTION_MUTE_BUZZER);
    gw_set_refresh();
}

/* =========================================================================
 * Den & Hen gio bat tat Callbacks (Trang 2 trong SETTING Node)
 * ========================================================================= */
static void relay_cancel_auto_commit(void)
{
    if (s_rly_commit_timer != NULL) {
        lv_timer_delete(s_rly_commit_timer);
        s_rly_commit_timer = NULL;
    }
}

static void relay_commit_node(uint8_t node_idx, const hmi_relay_t *r)
{
    relay_cancel_auto_commit();
    s_rly_dirty = false;
    if (node_idx >= HMI_NODE_COUNT || r == NULL) return;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    hmi_model_set_local_relay((uint8_t)(node_idx + 1U), r, lv_tick_get());
    if (!model.demo_mode) {
        report_send_error("RLYSET", hmi_proto_send_rlyset((uint8_t)(node_idx + 1U), r));
    }
    if (lv_screen_active() == s_detail) detail_refresh();
    else if (lv_screen_active() == s_node_set) node_set_refresh();
}

static void relay_commit(const hmi_relay_t *r)
{
    relay_commit_node(s_active_node, r);
}

static void relay_auto_commit_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    relay_cancel_auto_commit();
    if (s_rly_dirty && s_rly_dirty_node < HMI_NODE_COUNT) {
        hmi_model_t model;
        hmi_model_get_snapshot(&model);
        const hmi_relay_t r = model.nodes[s_rly_dirty_node].relay;
        relay_commit_node(s_rly_dirty_node, &r);
    }
}

static void relay_schedule_auto_commit(void)
{
    if (s_rly_commit_timer == NULL) {
        s_rly_commit_timer = lv_timer_create(relay_auto_commit_timer_cb, 450U, NULL);
    } else {
        lv_timer_reset(s_rly_commit_timer);
    }
}

static void relay_flush_pending_commit(void)
{
    if (s_rly_dirty && s_rly_dirty_node < HMI_NODE_COUNT) {
        hmi_model_t model;
        hmi_model_get_snapshot(&model);
        const hmi_relay_t r = model.nodes[s_rly_dirty_node].relay;
        relay_commit_node(s_rly_dirty_node, &r);
    } else {
        relay_cancel_auto_commit();
        s_rly_dirty = false;
    }
}

static void relay_mode_cb(lv_event_t *event)
{
    const hmi_relay_mode_t mode = (hmi_relay_mode_t)(intptr_t)lv_event_get_user_data(event);
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    hmi_relay_t r = model.nodes[s_active_node].relay;
    r.mode = mode;
    relay_commit(&r);
}

static void relay_sched_step_cb(lv_event_t *event)
{
    const intptr_t code = (intptr_t)lv_event_get_user_data(event);
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    hmi_relay_t r = model.nodes[s_active_node].relay;
    const int32_t delta = (code < 0) ? -1 : 1;
    const int32_t field = (code < 0) ? (int32_t)(-code) : (int32_t)code;
    if (field == 1) {
        r.on_min = (uint16_t)(((int32_t)r.on_min + delta + 1440) % 1440);
    } else if (field == 2) {
        r.off_min = (uint16_t)(((int32_t)r.off_min + delta + 1440) % 1440);
    }
    hmi_model_set_local_relay((uint8_t)(s_active_node + 1U), &r, lv_tick_get());
    s_rly_dirty = true;
    s_rly_dirty_node = s_active_node;
    if (lv_screen_active() == s_node_set) node_set_refresh();
    /* Tu dong gui RLYSET sau 450ms ngung bam/giu -1p/+1p de tranh spam UART2/LoRa */
    relay_schedule_auto_commit();
}

static void relay_cut_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    hmi_relay_t r = model.nodes[s_active_node].relay;
    r.auto_cut = !r.auto_cut;
    relay_commit(&r);
}

static void relay_reset_cb(lv_event_t *event)
{
    (void)event;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    hmi_relay_t r = model.nodes[s_active_node].relay;
    /* Gui lai lenh RLYSET de mo khoa trang thai tu ngat qua tai & dong bo lai STM32 */
    relay_commit(&r);
}

/* =========================================================================
 * Refresh Helpers (High-Contrast ILI9341)
 * ========================================================================= */
static void node_state_pill_colors(const ui_palette_t *p, hmi_node_state_t st,
                                   lv_color_t *bg, lv_color_t *bd, lv_color_t *fg, const char **txt)
{
    switch (st) {
    case HMI_NODE_ONLINE:     *bg = p->green_bg;  *bd = p->green;  *fg = p->green;          *txt = "ON";      break;
    case HMI_NODE_WARNING:    *bg = p->amber_bg;  *bd = p->amber;  *fg = p->amber;          *txt = "GẦN NG."; break;
    case HMI_NODE_ALARM:      *bg = p->red;       *bd = p->red;    *fg = lv_color_white();  *txt = "QUÁ TẢI"; break;
    case HMI_NODE_SENSOR_ERR: *bg = p->purple_bg; *bd = p->purple; *fg = p->purple;         *txt = "LỖI CB";  break;
    case HMI_NODE_OFFLINE:
    case HMI_NODE_WAIT:
    case HMI_NODE_STANDBY:
    default:                  *bg = p->red_bg;    *bd = p->red;    *fg = p->red;            *txt = "OFF";     break;
    }
}

static void home_update_clock_widgets(const hmi_model_t *m, const ui_palette_t *p,
                                    const struct tm *now_tm, bool has_time)
{
    char date_txt[32];
    if (has_time) {
        fmt_wday_date(now_tm, date_txt, sizeof(date_txt));
        set_txt_c(s_home_status, (m->net.state == HMI_NET_GW_LOST) ? p->red : p->sub);
    } else {
        snprintf(date_txt, sizeof(date_txt),
                 (m->net.state == HMI_NET_GW_LOST) ? "MẤT GATEWAY" : "Chờ đồng bộ");
        set_txt_c(s_home_status, (m->net.state == HMI_NET_GW_LOST) ? p->red : p->sub);
    }
    lv_label_set_text(s_home_status, date_txt);
    const lv_color_t clk_bd = (m->net.state == HMI_NET_GW_LOST) ? p->red : p->primary;
    update_clock_pill(&s_home_clk, p, clk_bd, now_tm, has_time);
}

static void home_refresh(void)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const ui_palette_t *p = ui_theme_palette(model.dark_theme);

    lv_color_t dot_c = p->primary;
    if (model.net.state == HMI_NET_WIFI_OK || model.net.state == HMI_NET_4G_OK) dot_c = p->green;
    else if (model.net.state == HMI_NET_CONNECTING || model.net.state == HMI_NET_MQTT_ERR) dot_c = p->amber;
    else if (model.net.state == HMI_NET_GW_LOST) dot_c = p->red;
    style_box(s_home_net_dot, dot_c, dot_c, 0, 5);

    const bool wifi_ok = (model.net.state == HMI_NET_WIFI_OK);
    lv_obj_set_hidden(s_home_wifi_ico, !wifi_ok);
    set_txt_c(s_home_wifi_ico, p->green);

    lv_obj_set_pos(s_home_mq_pill, wifi_ok ? 41 : 21, 4);
    lv_obj_set_size(s_home_mq_pill, wifi_ok ? 28 : 48, 17);

    const char *mq_txt = wifi_ok ? "MQ" :
        (model.net.state == HMI_NET_4G_OK)         ? (model.net.mqtt_ok ? "4G\xE2\x80\xA2MQ" : "4G") :
        (model.net.state == HMI_NET_OFFLINE_LOCAL) ? "Nội bộ" :
        (model.net.state == HMI_NET_GW_LOST)       ? "MẤT GW" :
        (model.net.state == HMI_NET_MQTT_ERR)      ? "Lỗi MQ" :
                                                     "Đang nối";
    const bool mq_ok = (model.net.state != HMI_NET_GW_LOST && model.net.mqtt_ok);
    const lv_color_t mq_bg = (model.net.state == HMI_NET_GW_LOST) ? p->red_bg :
                             mq_ok ? p->green_bg : p->amber_bg;
    const lv_color_t mq_bd = (model.net.state == HMI_NET_GW_LOST) ? p->red :
                             mq_ok ? p->green : p->amber;
    const lv_color_t mq_fg = (model.net.state == HMI_NET_GW_LOST) ? p->red :
                             mq_ok ? p->green : p->amber;
    style_box(s_home_mq_pill, mq_bg, mq_bd, 1, 5);
    lv_label_set_text(s_home_mq_lbl, mq_txt);
    set_txt_c(s_home_mq_lbl, mq_fg);

    struct tm now_tm = {0};
    const bool has_time = hmi_model_get_local_time(&now_tm);
    home_update_clock_widgets(&model, p, &now_tm, has_time);

    uint32_t online_cnt = 0U;
    uint32_t alarm_cnt = 0U;
    uint32_t err_cnt = 0U;
    uint32_t offline_cnt = 0U;

    for (uint32_t i = 0; i < HMI_NODE_COUNT; ++i) {
        const hmi_node_t *nd = &model.nodes[i];
        const bool connected = (nd->state == HMI_NODE_ONLINE || nd->state == HMI_NODE_WARNING ||
                                nd->state == HMI_NODE_ALARM || nd->state == HMI_NODE_SENSOR_ERR);
        if (connected) online_cnt++;
        if (nd->state == HMI_NODE_ALARM) alarm_cnt++;
        if (nd->state == HMI_NODE_SENSOR_ERR) err_cnt++;
        if (nd->state == HMI_NODE_OFFLINE) offline_cnt++;

        const lv_color_t acc = (nd->state == HMI_NODE_ALARM) ? p->red :
                               (nd->state == HMI_NODE_SENSOR_ERR) ? p->purple :
                               (nd->state == HMI_NODE_WARNING) ? p->amber :
                               connected ? p->node_acc[i] : p->muted;
        const lv_color_t card_bd = (nd->state == HMI_NODE_ALARM) ? p->red :
                                   (nd->state == HMI_NODE_SENSOR_ERR) ? p->purple :
                                   (nd->state == HMI_NODE_WARNING) ? p->amber : p->border;

        style_box(s_home_cards[i], p->card, card_bd, 2, 6);
        style_box(s_home_strips[i], acc, acc, 0, 2);

        /* Badge N01..N04 nen sang tuong phan cuc cao */
        style_box(s_home_badges[i], acc, acc, 0, 4);
        set_txt_c(s_home_badge_lbls[i], model.dark_theme ? lv_color_black() : lv_color_white());

        /* Icon Bong Den doc lap: Vang + tia sang = BAT, Xam = TAT, Do = NGAT QT */
        const bool lamp_on = (connected && nd->relay.actual_on && !nd->relay.tripped);
        if (!connected) {
            style_box(s_home_lamp_bulbs[i], p->track, p->muted, 1, LV_RADIUS_CIRCLE);
            style_box(s_home_lamp_bases[i], p->muted, p->muted, 0, 1);
        } else if (nd->relay.tripped) {
            style_box(s_home_lamp_bulbs[i], p->red, lv_color_white(), 1, LV_RADIUS_CIRCLE);
            style_box(s_home_lamp_bases[i], p->sub, p->sub, 0, 1);
        } else if (lamp_on) {
            const lv_color_t yellow = lv_color_hex(0xFACC15);
            style_box(s_home_lamp_bulbs[i], yellow, p->amber, 1, LV_RADIUS_CIRCLE);
            style_box(s_home_lamp_bases[i], p->sub, p->sub, 0, 1);
        } else {
            style_box(s_home_lamp_bulbs[i], p->track, p->muted, 1, LV_RADIUS_CIRCLE);
            style_box(s_home_lamp_bases[i], p->muted, p->muted, 0, 1);
        }
        for (uint32_t r = 0; r < 3; ++r) {
            lv_obj_set_hidden(s_home_lamp_rays[i][r], !lamp_on);
        }

        /* Cham tron trang thai ket noi Node: Xanh la = ON, Do = OFF */
        const lv_color_t node_dot_c = connected ? p->green : p->red;
        style_box(s_home_st_dots[i], node_dot_c, node_dot_c, 0, 5);

        lv_color_t pill_bg, pill_bd, pill_fg;
        const char *pill_txt = "OFF";
        node_state_pill_colors(p, nd->state, &pill_bg, &pill_bd, &pill_fg, &pill_txt);
        if (connected && nd->relay.tripped) {
            pill_bg = p->red;
            pill_bd = p->red;
            pill_fg = lv_color_white();
            pill_txt = "NGẮT QT";
        }
        style_box(s_home_st_pills[i], pill_bg, pill_bd, 1, 5);
        lv_label_set_text(s_home_st_lbls[i], pill_txt);
        set_txt_c(s_home_st_lbls[i], pill_fg);

        const bool pzem_err = (nd->status & HMI_ST_PZEM_ERR) != 0U;
        const bool dht_err  = (nd->status & HMI_ST_DHT_ERR) != 0U;

        const uint8_t masks[4] = {HMI_MASK_VOLT, HMI_MASK_AMP, HMI_MASK_WATT, HMI_MASK_TEMP};
        const lv_color_t base_cols[4] = {p->val_v, p->val_a, p->val_w, p->val_t};
        const bool errs[4] = {pzem_err, pzem_err, pzem_err, dht_err};
        char vals[4][16];

        if (connected && nd->has_data) {
            if (pzem_err) {
                snprintf(vals[0], sizeof(vals[0]), "ERR");
                snprintf(vals[1], sizeof(vals[1]), "ERR");
                snprintf(vals[2], sizeof(vals[2]), "PZEM");
            } else {
                snprintf(vals[0], sizeof(vals[0]), "%.1fV", nd->voltage_x10 / 10.0f);
                snprintf(vals[1], sizeof(vals[1]), "%.2fA", nd->current_ma / 1000.0f);
                snprintf(vals[2], sizeof(vals[2]), "%.0fW", nd->power_mw / 1000.0f);
            }
            if (dht_err) {
                snprintf(vals[3], sizeof(vals[3]), "DHT");
            } else {
                snprintf(vals[3], sizeof(vals[3]), "%.1f\xC2\xB0""C", nd->temp_x10 / 10.0f);
            }
        } else {
            snprintf(vals[0], sizeof(vals[0]), "--.-V");
            snprintf(vals[1], sizeof(vals[1]), "-.--A");
            snprintf(vals[2], sizeof(vals[2]), "---W");
            snprintf(vals[3], sizeof(vals[3]), "--.-\xC2\xB0""C");
        }

        for (uint32_t m = 0; m < 4; ++m) {
            const bool is_al = connected && ((nd->alarm_mask & masks[m]) != 0U);
            const bool is_wn = connected && !is_al && ((nd->warn_mask & masks[m]) != 0U);
            const bool is_er = connected && errs[m];

            const lv_color_t t_bg = is_al ? p->red_bg : (is_er ? p->purple_bg : (is_wn ? p->amber_bg : p->card2));
            const lv_color_t t_bd = is_al ? p->red : (is_er ? p->purple : (is_wn ? p->amber : p->divider));
            const lv_color_t bar_c = is_al ? p->red : (is_er ? p->purple : (is_wn ? p->amber : base_cols[m]));
            const lv_color_t v_c   = is_al ? p->red : (is_er ? p->purple : (is_wn ? p->amber :
                                     (connected ? base_cols[m] : p->muted)));

            style_box(s_home_tiles[i][m], t_bg, t_bd, 1, 4);
            style_box(s_home_tile_bars[i][m], bar_c, bar_c, 0, 1);
            lv_label_set_text(s_home_tile_vals[i][m], vals[m]);
            set_txt_c(s_home_tile_vals[i][m], v_c);
        }
    }

    char sum[40];
    if (alarm_cnt > 0U) {
        snprintf(sum, sizeof(sum), "%lu/4 ON \xE2\x80\xA2 %lu QUÁ TẢI",
                 (unsigned long)online_cnt, (unsigned long)alarm_cnt);
        style_box(s_home_sum_pill, p->red, p->red, 0, 5);
        set_txt_c(s_home_sum_lbl, lv_color_white());
    } else if (err_cnt > 0U) {
        snprintf(sum, sizeof(sum), "%lu/4 ON \xE2\x80\xA2 %lu LỖI CB",
                 (unsigned long)online_cnt, (unsigned long)err_cnt);
        style_box(s_home_sum_pill, p->purple_bg, p->purple, 1, 5);
        set_txt_c(s_home_sum_lbl, p->purple);
    } else if (offline_cnt > 0U) {
        snprintf(sum, sizeof(sum), "%lu/4 ON \xE2\x80\xA2 %lu OFF",
                 (unsigned long)online_cnt, (unsigned long)offline_cnt);
        style_box(s_home_sum_pill, p->red_bg, p->red, 1, 5);
        set_txt_c(s_home_sum_lbl, p->red);
    } else if (online_cnt == 0U) {
        snprintf(sum, sizeof(sum), "0/4 ON \xE2\x80\xA2 OFF");
        style_box(s_home_sum_pill, p->red_bg, p->red, 1, 5);
        set_txt_c(s_home_sum_lbl, p->red);
    } else {
        if (model.alarm_log_count > 0U) {
            snprintf(sum, sizeof(sum), "%lu/4 ON \xE2\x80\xA2 LOG(%u)",
                     (unsigned long)online_cnt, (unsigned)model.alarm_log_count);
        } else {
            snprintf(sum, sizeof(sum), "%lu/4 ON \xE2\x80\xA2 AN TOÀN", (unsigned long)online_cnt);
        }
        style_box(s_home_sum_pill, p->green_bg, p->green, 1, 5);
        set_txt_c(s_home_sum_lbl, p->green);
    }
    lv_label_set_text(s_home_sum_lbl, sum);
}

static int32_t calc_fill_w(uint32_t cur, uint32_t max_v, int32_t track_w)
{
    if (max_v == 0U || cur == 0U) return 0;
    uint64_t w = (uint64_t)cur * (uint64_t)track_w / (uint64_t)max_v;
    if (w > (uint64_t)track_w) w = (uint64_t)track_w;
    if (w < 4U) w = 4U;
    return (int32_t)w;
}

static void detail_refresh(void)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const ui_palette_t *p = ui_theme_palette(model.dark_theme);
    const hmi_node_t *nd = &model.nodes[s_active_node];
    const hmi_node_limits_t *l = &nd->limits;

    char title[24];
    snprintf(title, sizeof(title), "NODE %02u", (unsigned)(s_active_node + 1U));
    lv_label_set_text(s_detail_title, title);
    set_txt_c(s_detail_title, p->node_acc[s_active_node]);

    const bool connected = (nd->state == HMI_NODE_ONLINE || nd->state == HMI_NODE_WARNING ||
                            nd->state == HMI_NODE_ALARM || nd->state == HMI_NODE_SENSOR_ERR);
    const lv_color_t det_dot_c = connected ? p->green : p->red;
    style_box(s_detail_st_dot, det_dot_c, det_dot_c, 0, 5);

    lv_color_t pill_bg, pill_bd, pill_fg;
    const char *pill_txt = "OFF";
    node_state_pill_colors(p, nd->state, &pill_bg, &pill_bd, &pill_fg, &pill_txt);
    style_box(s_detail_st_pill, pill_bg, pill_bd, 1, 5);
    lv_label_set_text(s_detail_st_lbl, pill_txt);
    set_txt_c(s_detail_st_lbl, pill_fg);

    char lims[6][20];
    snprintf(lims[0], sizeof(lims[0]), "<%uV", (unsigned)l->volt_max);
    snprintf(lims[1], sizeof(lims[1]), "<%.1fA", l->amp_max_x10 / 10.0f);
    snprintf(lims[2], sizeof(lims[2]), "<%uW", (unsigned)l->watt_max);
    snprintf(lims[3], sizeof(lims[3]), "kWh");
    snprintf(lims[4], sizeof(lims[4]), "<%u\xC2\xB0""C", (unsigned)l->temp_max);
    snprintf(lims[5], sizeof(lims[5]), "<%u%%", (unsigned)l->hum_max);

    char vals[6][24];
    int32_t fills[6] = {0, 0, 0, 0, 0, 0};
    const int32_t tw = 134;
    const bool pzem_err = (nd->status & HMI_ST_PZEM_ERR) != 0U;
    const bool dht_err  = (nd->status & HMI_ST_DHT_ERR) != 0U;
    if (connected && nd->has_data) {
        if (pzem_err) {
            snprintf(vals[0], sizeof(vals[0]), "LỖI PZEM");
            snprintf(vals[1], sizeof(vals[1]), "LỖI PZEM");
            snprintf(vals[2], sizeof(vals[2]), "LỖI PZEM");
            snprintf(vals[3], sizeof(vals[3]), "--");
        } else {
            snprintf(vals[0], sizeof(vals[0]), "%.1f V", nd->voltage_x10 / 10.0f);
            snprintf(vals[1], sizeof(vals[1]), "%.2f A", nd->current_ma / 1000.0f);
            snprintf(vals[2], sizeof(vals[2]), "%.0f W", nd->power_mw / 1000.0f);
            snprintf(vals[3], sizeof(vals[3]), "%.2f", nd->energy_wh / 1000.0f);
            fills[0] = calc_fill_w(nd->voltage_x10, (uint32_t)l->volt_max * 10U, tw);
            fills[1] = calc_fill_w(nd->current_ma, (uint32_t)l->amp_max_x10 * 100U, tw);
            fills[2] = calc_fill_w(nd->power_mw, (uint32_t)l->watt_max * 1000U, tw);
            fills[3] = nd->energy_wh > 0U ? (tw * 60 / 100) : 0;
        }
        if (dht_err) {
            snprintf(vals[4], sizeof(vals[4]), "LỖI DHT");
            snprintf(vals[5], sizeof(vals[5]), "LỖI DHT");
        } else {
            snprintf(vals[4], sizeof(vals[4]), "%.1f\xC2\xB0""C", nd->temp_x10 / 10.0f);
            snprintf(vals[5], sizeof(vals[5]), "%u %%", (unsigned)nd->hum_pct);
            fills[4] = nd->temp_x10 > 0 ? calc_fill_w((uint32_t)nd->temp_x10, (uint32_t)l->temp_max * 10U, tw) : 0;
            fills[5] = calc_fill_w(nd->hum_pct, l->hum_max, tw);
        }
    } else {
        for (uint32_t i = 0; i < 6; ++i) snprintf(vals[i], sizeof(vals[i]), "--");
    }

    const uint8_t masks[6] = {HMI_MASK_VOLT, HMI_MASK_AMP, HMI_MASK_WATT, 0U, HMI_MASK_TEMP, HMI_MASK_HUM};
    const bool card_err[6] = {pzem_err, pzem_err, pzem_err, pzem_err, dht_err, dht_err};
    for (uint32_t i = 0; i < 6; ++i) {
        const bool is_err = connected && nd->has_data && card_err[i];
        const bool al = connected && !card_err[i] && masks[i] != 0U && ((nd->alarm_mask & masks[i]) != 0U);
        const lv_color_t c = (connected && card_err[i]) ? p->purple :
                             al ? p->red : (connected ? param_color(p, i) : p->muted);
        lv_obj_set_style_text_font(s_detail_values[i],
                                   is_err ? &ui_font_vn_14 : &lv_font_montserrat_20, LV_PART_MAIN);
        lv_label_set_text(s_detail_lims[i], lims[i]);
        lv_label_set_text(s_detail_values[i], vals[i]);
        set_txt_c(s_detail_values[i], c);
        style_box(s_detail_acc_bars[i], (connected && card_err[i]) ? p->purple : (al ? p->red : param_color(p, i)),
                  (connected && card_err[i]) ? p->purple : (al ? p->red : param_color(p, i)), 0, 2);
        lv_obj_set_width(s_detail_fills[i], fills[i]);
        style_box(s_detail_fills[i], c, c, 0, 2);
    }

    const hmi_relay_t *r = &nd->relay;
    char diag[48];
    struct tm now_tm = {0};
    const bool has_time = hmi_model_get_local_time(&now_tm);
    if (has_time) {
        char dstr[16];
        fmt_wday_date(&now_tm, dstr, sizeof(dstr));
        snprintf(diag, sizeof(diag), "RF:%d \xE2\x80\xA2 %s",
                 nd->has_rf ? (int)nd->rssi : 0, dstr);
    } else {
        snprintf(diag, sizeof(diag), "RF:%ddBm \xE2\x80\xA2 %us",
                 nd->has_rf ? (int)nd->rssi : 0,
                 (unsigned)l->period_s);
    }
    lv_label_set_text(s_detail_diag, diag);
    set_txt_c(s_detail_diag, p->sub);
    update_clock_pill(&s_detail_clk, p, p->primary, &now_tm, has_time);

    lv_color_t lp_bg = p->card;
    lv_color_t lp_bd = p->divider;
    lv_color_t lp_dot = p->muted;
    lv_color_t lp_fg = p->muted;
    const char *lp_txt = "ĐÈN: --";
    if (connected) {
        if (r->tripped) {
            lp_bg = p->red;
            lp_bd = p->red;
            lp_dot = lv_color_white();
            lp_fg = lv_color_white();
            lp_txt = "NGẮT QT";
        } else if (r->actual_on) {
            lp_bg = p->green_bg;
            lp_bd = p->green;
            lp_dot = p->green;
            lp_fg = p->green;
            lp_txt = "ĐÈN BẬT";
        } else {
            lp_bg = p->card;
            lp_bd = p->divider;
            lp_dot = p->muted;
            lp_fg = p->sub;
            lp_txt = "ĐÈN TẮT";
        }
    }
    style_box(s_detail_lamp_pill, lp_bg, lp_bd, 1, 5);
    style_box(s_detail_lamp_dot, lp_dot, lp_dot, 0, 4);
    lv_label_set_text(s_detail_lamp_lbl, lp_txt);
    set_txt_c(s_detail_lamp_lbl, lp_fg);

    const char *sensor_err_txt =
        ((nd->status & HMI_ST_PZEM_ERR) && (nd->status & HMI_ST_DHT_ERR)) ? "LỖI CB PZEM + DHT11" :
        (nd->status & HMI_ST_PZEM_ERR) ? "LỖI CẢM BIẾN PZEM" :
        (nd->status & HMI_ST_DHT_ERR)  ? "LỖI CẢM BIẾN DHT11" :
                                         "LỖI CẢM BIẾN";
    const char *banner_txt =
        !connected                       ? "NODE MẤT KẾT NỐI (OFF)" :
        r->tripped                       ? "ĐÈN TỰ NGẮT QUÁ TẢI! (VÀO SETTING MỞ)" :
        nd->alarm_mask                   ? "VƯỢT NGƯỠNG - CẢNH BÁO!" :
        nd->warn_mask                    ? "GẦN NGƯỠNG - THEO DÕI" :
        nd->state == HMI_NODE_SENSOR_ERR ? sensor_err_txt :
                                           "NODE ĐÃ KẾT NỐI (ON) • AN TOÀN";
    const lv_color_t b_bg =
        !connected                       ? p->red_bg :
        (r->tripped || nd->alarm_mask)   ? p->red :
        nd->warn_mask                    ? p->amber_bg :
        nd->state == HMI_NODE_SENSOR_ERR ? p->purple_bg : p->green_bg;
    const lv_color_t b_bd =
        !connected                       ? p->red :
        (r->tripped || nd->alarm_mask)   ? p->red :
        nd->warn_mask                    ? p->amber :
        nd->state == HMI_NODE_SENSOR_ERR ? p->purple : p->green;
    const lv_color_t b_fg =
        !connected                       ? p->red :
        (r->tripped || nd->alarm_mask)   ? lv_color_white() :
        nd->warn_mask                    ? p->amber :
        nd->state == HMI_NODE_SENSOR_ERR ? p->purple : p->green;

    style_box(s_detail_alert_box, b_bg, b_bd, 2, 6);
    lv_label_set_text(s_detail_alert_lbl, banner_txt);
    set_txt_c(s_detail_alert_lbl, b_fg);
}

static void node_set_refresh(void)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const ui_palette_t *p = ui_theme_palette(model.dark_theme);

    if (model.last_ack.counter != s_seen_ack_cnt) {
        s_seen_ack_cnt = model.last_ack.counter;
        if (strcmp(model.last_ack.cmd, "SET") == 0 &&
            model.last_ack.id == (uint8_t)(s_active_node + 1U)) {
            s_save_state = (model.last_ack.err == 0U) ? 2U : 4U;
            s_save_ts_ms = lv_tick_get();
        } else if (strcmp(model.last_ack.cmd, "NODESYNC") == 0 &&
                   model.last_ack.id == (uint8_t)(s_active_node + 1U) &&
                   model.last_ack.err == 0U) {
            s_save_state = 3U;
            s_save_ts_ms = lv_tick_get();
        }
    }

    node_edit_load_from_model(&model, false);
    const hmi_node_limits_t *l = &s_edit_lim;
    const bool synced = model.nodes[s_active_node].config_synced;

    char title[32];
    snprintf(title, sizeof(title), "SETTING N%02u%s", (unsigned)(s_active_node + 1U),
             s_edit_dirty ? "*" : (synced ? "" : "…"));
    lv_label_set_text(s_node_title, title);

    lv_obj_t *save_lbl = lv_obj_get_child(s_node_save_btn, 0);
    if (s_edit_dirty) {
        lv_label_set_text(save_lbl, "LƯU*");
        style_solid_btn(s_node_save_btn, p->amber, lv_color_black());
    } else if (s_save_state == 1U) {
        lv_label_set_text(save_lbl, "GỬI..");
        style_outline_btn(s_node_save_btn, p->card, p->primary, p->primary);
    } else if (s_save_state == 2U) {
        lv_label_set_text(save_lbl, "GW OK");
        style_solid_btn(s_node_save_btn, p->primary, p->primary_txt);
    } else if (s_save_state == 3U) {
        lv_label_set_text(save_lbl, "N-OK");
        style_solid_btn(s_node_save_btn, p->green, model.dark_theme ? lv_color_black() : lv_color_white());
    } else if (s_save_state == 4U) {
        lv_label_set_text(save_lbl, "LỖI!");
        style_solid_btn(s_node_save_btn, p->red, lv_color_white());
    } else {
        lv_label_set_text(save_lbl, "LƯU");
        style_solid_btn(s_node_save_btn, p->green, model.dark_theme ? lv_color_black() : lv_color_white());
    }

    char vals[6][24];
    snprintf(vals[0], sizeof(vals[0]), "%us", (unsigned)l->period_s);
    snprintf(vals[1], sizeof(vals[1]), "%uV", (unsigned)l->volt_max);
    snprintf(vals[2], sizeof(vals[2]), "%.1fA", l->amp_max_x10 / 10.0f);
    snprintf(vals[3], sizeof(vals[3]), "%uW", (unsigned)l->watt_max);
    snprintf(vals[4], sizeof(vals[4]), "%u\xC2\xB0""C", (unsigned)l->temp_max);
    snprintf(vals[5], sizeof(vals[5]), "%u%%", (unsigned)l->hum_max);

    const lv_color_t val_cols[6] = {p->primary, p->val_v, p->val_a, p->val_w, p->val_t, p->val_h};
    for (uint32_t i = 0; i < 6; ++i) {
        const bool enabled = (i == 0U) || ((l->en_mask & (1U << (i - 1U))) != 0U);
        lv_label_set_text(s_node_values[i], vals[i]);
        set_txt_c(s_node_values[i], enabled ? val_cols[i] : p->muted);
    }
    for (uint32_t i = 0; i < 5; ++i) {
        const bool enabled = (l->en_mask & (1U << i)) != 0U;
        lv_label_set_text(s_node_en_lbls[i], enabled ? "BẬT" : "TẮT");
        style_outline_btn(s_node_en_btns[i],
                          enabled ? p->green_bg : p->card,
                          enabled ? p->green : p->divider,
                          enabled ? p->green : p->muted);
    }

    bool gw_bz_snd = false;
    get_buzzer_state(&model, NULL, NULL, &gw_bz_snd, NULL);
    const bool this_node_snd = (model.nodes[s_active_node].state == HMI_NODE_ALARM &&
                                l->buzzer_node != 0U);
    if (this_node_snd) {
        lv_label_set_text(s_bz_node_lbl, "CÒI NODE: KÊU");
        style_solid_btn(s_bz_node_btn, p->red, lv_color_white());
    } else if (l->buzzer_node != 0U) {
        lv_label_set_text(s_bz_node_lbl, "CÒI NODE: BẬT");
        style_outline_btn(s_bz_node_btn, p->green_bg, p->green, p->green);
    } else {
        lv_label_set_text(s_bz_node_lbl, "CÒI NODE: TẮT");
        style_outline_btn(s_bz_node_btn, p->card, p->divider, p->muted);
    }

    if (gw_bz_snd && l->buzzer_gw != 0U) {
        lv_label_set_text(s_bz_gw_lbl, "CÒI GW: KÊU");
        style_solid_btn(s_bz_gw_btn, p->red, lv_color_white());
    } else if (l->buzzer_gw != 0U) {
        lv_label_set_text(s_bz_gw_lbl, "CÒI GW: BẬT");
        style_outline_btn(s_bz_gw_btn, p->green_bg, p->green, p->green);
    } else {
        lv_label_set_text(s_bz_gw_lbl, "CÒI GW: TẮT");
        style_outline_btn(s_bz_gw_btn, p->card, p->divider, p->muted);
    }

    /* ---- Trang 2/2: Den & Hen gio bat tat ---- */
    const hmi_relay_t *r = &model.nodes[s_active_node].relay;
    char hdr_buf[36];
    struct tm now_tm = {0};
    const bool has_time = hmi_model_get_local_time(&now_tm);
    if (has_time) {
        char dstr[16];
        fmt_wday_date(&now_tm, dstr, sizeof(dstr));
        snprintf(hdr_buf, sizeof(hdr_buf), "ĐÈN \xE2\x80\xA2 %s", dstr);
    } else {
        snprintf(hdr_buf, sizeof(hdr_buf), "ĐÈN \xE2\x80\xA2 Chờ giờ");
    }
    lv_label_set_text(s_rly_title, hdr_buf);
    update_clock_pill(&s_rly_clk, p, p->primary, &now_tm, has_time);

    if (r->tripped) {
        style_box(s_rly_st_pill, p->red, p->red, 0, 5);
        lv_label_set_text(s_rly_st_lbl, "NGẮT QT!");
        set_txt_c(s_rly_st_lbl, lv_color_white());
    } else if (r->actual_on) {
        style_box(s_rly_st_pill, p->green_bg, p->green, 1, 5);
        lv_label_set_text(s_rly_st_lbl, "ĐANG BẬT");
        set_txt_c(s_rly_st_lbl, p->green);
    } else {
        style_box(s_rly_st_pill, p->card, p->divider, 1, 5);
        lv_label_set_text(s_rly_st_lbl, "ĐANG TẮT");
        set_txt_c(s_rly_st_lbl, p->muted);
    }

    const hmi_relay_mode_t modes[3] = {HMI_RELAY_OFF, HMI_RELAY_ON, HMI_RELAY_AUTO};
    for (uint32_t i = 0; i < 3; ++i) {
        const bool act = (r->mode == modes[i]);
        if (act) {
            const lv_color_t c = (i == 0U) ? p->red : ((i == 1U) ? p->green : p->primary);
            style_solid_btn(s_rly_mode_btns[i], c,
                            (i == 1U && model.dark_theme) ? lv_color_black() : lv_color_white());
        } else {
            style_outline_btn(s_rly_mode_btns[i], p->card, p->border, p->text);
        }
    }

    char tbuf[16];
    snprintf(tbuf, sizeof(tbuf), "%02u:%02u", (unsigned)(r->on_min / 60U), (unsigned)(r->on_min % 60U));
    lv_label_set_text(s_rly_sched_vals[0], tbuf);
    set_txt_c(s_rly_sched_vals[0], (r->mode == HMI_RELAY_AUTO) ? p->green : p->muted);

    snprintf(tbuf, sizeof(tbuf), "%02u:%02u", (unsigned)(r->off_min / 60U), (unsigned)(r->off_min % 60U));
    lv_label_set_text(s_rly_sched_vals[1], tbuf);
    set_txt_c(s_rly_sched_vals[1], (r->mode == HMI_RELAY_AUTO) ? p->amber : p->muted);

    lv_label_set_text(s_rly_cut_lbl, r->auto_cut ? "TỰ NGẮT QUÁ TẢI: BẬT" : "TỰ NGẮT QUÁ TẢI: TẮT");
    style_outline_btn(s_rly_cut_btn,
                      r->auto_cut ? p->green_bg : p->card,
                      r->auto_cut ? p->green : p->divider,
                      r->auto_cut ? p->green : p->muted);

    lv_label_set_text(lv_obj_get_child(s_rly_reset_btn, 0),
                      r->tripped ? "MỞ KHÓA" : "GỬI LẠI");
    if (r->tripped) {
        style_solid_btn(s_rly_reset_btn, p->amber, lv_color_black());
    } else {
        style_outline_btn(s_rly_reset_btn, p->btn_bg, p->primary, p->primary);
    }

    /* Chuyen trang 1/2 <-> 2/2 trong cung man SETTING */
    lv_obj_set_hidden(s_node_p1, s_node_set_page != 0U);
    lv_obj_set_hidden(s_node_p2, s_node_set_page != 1U);
    lv_label_set_text(s_node_pg_lbl, (s_node_set_page == 0U) ? "Trang 1/2" : "Trang 2/2");
    if (s_node_set_page == 0U) {
        style_outline_btn(s_node_pg_prev_btn, p->card, p->divider, p->muted);
        style_solid_btn(s_node_pg_next_btn, p->primary, p->primary_txt);
    } else {
        style_solid_btn(s_node_pg_prev_btn, p->primary, p->primary_txt);
        style_outline_btn(s_node_pg_next_btn, p->card, p->divider, p->muted);
    }
}

static void net_set_refresh(void)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const ui_palette_t *p = ui_theme_palette(model.dark_theme);

    const bool net_ok = (model.net.state == HMI_NET_WIFI_OK || model.net.state == HMI_NET_4G_OK);
    const lv_color_t pill_bg = net_ok ? p->green_bg :
                               (model.net.state == HMI_NET_GW_LOST ? p->red : p->amber_bg);
    const lv_color_t pill_bd = net_ok ? p->green :
                               (model.net.state == HMI_NET_GW_LOST ? p->red : p->amber);
    const lv_color_t pill_fg = net_ok ? p->green :
                               (model.net.state == HMI_NET_GW_LOST ? lv_color_white() : p->amber);
    style_box(s_net_pill, pill_bg, pill_bd, 1, 5);
    lv_label_set_text(s_net_pill_lbl, hmi_net_state_label(model.net.state));
    set_txt_c(s_net_pill_lbl, pill_fg);

    char line1[96];
    if (model.net.active == HMI_NET_ACT_4G || model.net.mode == HMI_NET_MODE_4G) {
        snprintf(line1, sizeof(line1), "4G: %s (CSQ %u) \xE2\x80\xA2 %s",
                 model.net.operator_name, (unsigned)model.net.g4_csq, model.net.ip);
    } else {
        snprintf(line1, sizeof(line1), "Wi-Fi: %s (%d) \xE2\x80\xA2 %s",
                 model.net.ssid, (int)model.net.wifi_rssi, model.net.ip);
    }
    lv_label_set_text(s_net_info_line1, line1);

    char line2[64];
    struct tm now_tm = {0};
    const bool has_time = hmi_model_get_local_time(&now_tm);
    if (has_time) {
        char dstr[16];
        fmt_wday_date(&now_tm, dstr, sizeof(dstr));
        snprintf(line2, sizeof(line2), "MQTT: %s \xE2\x80\xA2 %s",
                 model.net.mqtt_ok ? "OK" : (model.net.mqtt_en ? "Chờ" : "Tắt"),
                 dstr);
    } else {
        snprintf(line2, sizeof(line2), "MQTT: %s \xE2\x80\xA2 4G: %s \xE2\x80\xA2 Chờ giờ",
                 model.net.mqtt_ok ? "OK" : (model.net.mqtt_en ? "Chờ" : "Tắt"),
                 model.net.g4_ok ? model.net.operator_name : "OFF");
    }
    lv_label_set_text(s_net_info_line2, line2);
    update_clock_pill(&s_net_clk, p, p->primary, &now_tm, has_time);

    const hmi_net_mode_t modes[4] = {HMI_NET_MODE_WIFI, HMI_NET_MODE_4G,
                                     HMI_NET_MODE_AUTO, HMI_NET_MODE_OFF};
    for (uint32_t i = 0; i < 4; ++i) {
        const bool act = (model.net.mode == modes[i]);
        if (act) style_solid_btn(s_net_mode_btns[i], p->green, model.dark_theme ? lv_color_black() : lv_color_white());
        else style_outline_btn(s_net_mode_btns[i], p->card, p->border, p->text);
    }

    lv_label_set_text(lv_obj_get_child(s_net_mqtt_btn, 0),
                      model.net.mqtt_en ? "MQTT: BẬT" : "MQTT: TẮT");
    style_outline_btn(s_net_mqtt_btn,
                      model.net.mqtt_en ? p->green_bg : p->card,
                      model.net.mqtt_en ? p->green : p->divider,
                      model.net.mqtt_en ? p->green : p->muted);

    bool gw_bz_on = false, nd_bz_on = false, gw_snd = false, nd_snd = false;
    get_buzzer_state(&model, &gw_bz_on, &nd_bz_on, &gw_snd, &nd_snd);
    if (gw_snd || nd_snd) {
        lv_label_set_text(lv_obj_get_child(s_net_mute_btn, 0), "TẮT CÒI!");
        style_solid_btn(s_net_mute_btn, p->red, lv_color_white());
    } else if (gw_bz_on && nd_bz_on) {
        lv_label_set_text(lv_obj_get_child(s_net_mute_btn, 0), "CÒI: BẬT");
        style_outline_btn(s_net_mute_btn, p->green_bg, p->green, p->green);
    } else if (gw_bz_on) {
        lv_label_set_text(lv_obj_get_child(s_net_mute_btn, 0), "CÒI: GW");
        style_outline_btn(s_net_mute_btn, p->amber_bg, p->amber, p->amber);
    } else if (nd_bz_on) {
        lv_label_set_text(lv_obj_get_child(s_net_mute_btn, 0), "CÒI: NODE");
        style_outline_btn(s_net_mute_btn, p->amber_bg, p->amber, p->amber);
    } else {
        lv_label_set_text(lv_obj_get_child(s_net_mute_btn, 0), "CÒI: TẮT");
        style_outline_btn(s_net_mute_btn, p->card, p->divider, p->muted);
    }

    lv_label_set_text(lv_obj_get_child(s_net_demo_btn, 0),
                      model.demo_mode ? "DEMO: BẬT" : "DEMO: TẮT");
    style_outline_btn(s_net_demo_btn,
                      model.demo_mode ? p->amber_bg : p->card,
                      model.demo_mode ? p->amber : p->divider,
                      model.demo_mode ? p->amber : p->muted);

    /* Thanh keo do sang man hinh (10% - 100%) */
    lv_obj_set_style_bg_color(s_net_bl_slider, p->track, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_net_bl_slider, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_color(s_net_bl_slider, p->border, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_net_bl_slider, 1, LV_PART_MAIN);
    lv_obj_set_style_radius(s_net_bl_slider, LV_RADIUS_CIRCLE, LV_PART_MAIN);

    lv_obj_set_style_bg_color(s_net_bl_slider, p->primary, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s_net_bl_slider, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_net_bl_slider, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);

    lv_obj_set_style_bg_color(s_net_bl_slider, lv_color_white(), LV_PART_KNOB);
    lv_obj_set_style_bg_opa(s_net_bl_slider, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_border_color(s_net_bl_slider, p->primary, LV_PART_KNOB);
    lv_obj_set_style_border_width(s_net_bl_slider, 3, LV_PART_KNOB);
    lv_obj_set_style_pad_all(s_net_bl_slider, 5, LV_PART_KNOB);
    lv_obj_set_style_radius(s_net_bl_slider, LV_RADIUS_CIRCLE, LV_PART_KNOB);

    uint8_t bl_pct = model.brightness_pct;
    if (bl_pct < 10U) bl_pct = 10U;
    if (bl_pct > 100U) bl_pct = 100U;
    if (!lv_obj_has_state(s_net_bl_slider, LV_STATE_PRESSED)) {
        lv_slider_set_value(s_net_bl_slider, (int32_t)bl_pct, LV_ANIM_OFF);
        char bl_buf[8];
        snprintf(bl_buf, sizeof(bl_buf), "%u%%", (unsigned)bl_pct);
        lv_label_set_text(s_net_bl_val_lbl, bl_buf);
    }
    set_txt_c(s_net_bl_val_lbl, p->primary);
    if (!lv_obj_is_hidden(s_scan_panel)) {
        wifi_scan_refresh();
    }
}

static void gw_info_refresh(void)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const ui_palette_t *p = ui_theme_palette(model.dark_theme);
    const hmi_gw_env_t *g = &model.gw_env;
    const hmi_gw_limits_t *l = &g->limits;

    const bool net_ok = (model.net.state == HMI_NET_WIFI_OK || model.net.state == HMI_NET_4G_OK);
    const bool gw_lost = (model.net.state == HMI_NET_GW_LOST);
    const lv_color_t pill_bg = net_ok ? p->green_bg : (gw_lost ? p->red : p->amber_bg);
    const lv_color_t pill_bd = net_ok ? p->green : (gw_lost ? p->red : p->amber);
    const lv_color_t pill_fg = net_ok ? p->green : (gw_lost ? lv_color_white() : p->amber);
    style_box(s_gw_st_pill, pill_bg, pill_bd, 1, 5);
    lv_label_set_text(s_gw_st_lbl, hmi_net_state_label(model.net.state));
    set_txt_c(s_gw_st_lbl, pill_fg);

    char lims[6][24];
    snprintf(lims[0], sizeof(lims[0]), "<%u\xC2\xB0""C", (unsigned)l->temp_max);
    snprintf(lims[1], sizeof(lims[1]), "<%u%%", (unsigned)l->hum_max);
    if (model.net.wifi_ok) snprintf(lims[2], sizeof(lims[2]), "%ddBm", (int)model.net.wifi_rssi);
    else snprintf(lims[2], sizeof(lims[2]), "OFF");
    if (model.net.g4_ok) snprintf(lims[3], sizeof(lims[3]), "CSQ %u", (unsigned)model.net.g4_csq);
    else snprintf(lims[3], sizeof(lims[3]), "OFF");
    snprintf(lims[4], sizeof(lims[4]), "%s",
             model.net.mqtt_ok ? "MQ OK" : (model.net.mqtt_en ? "Chờ MQ" : "MQ Tắt"));
    snprintf(lims[5], sizeof(lims[5]), "433MHz");

    uint32_t online_cnt = 0U;
    for (uint32_t i = 0; i < HMI_NODE_COUNT; ++i) {
        const hmi_node_state_t st = model.nodes[i].state;
        if (st == HMI_NODE_ONLINE || st == HMI_NODE_WARNING || st == HMI_NODE_ALARM) {
            online_cnt++;
        }
    }

    char vals[6][36];
    int32_t fills[2] = {0, 0};
    const int32_t tw = 134;
    if (!gw_lost && g->has_dht && (g->status & HMI_ST_DHT_ERR) == 0U) {
        snprintf(vals[0], sizeof(vals[0]), "%.1f\xC2\xB0""C", g->temp_x10 / 10.0f);
        snprintf(vals[1], sizeof(vals[1]), "%u %%", (unsigned)g->hum_pct);
        fills[0] = g->temp_x10 > 0 ? calc_fill_w((uint32_t)g->temp_x10, (uint32_t)l->temp_max * 10U, tw) : 0;
        fills[1] = calc_fill_w(g->hum_pct, l->hum_max, tw);
    } else if (!gw_lost && g->has_dht && (g->status & HMI_ST_DHT_ERR) != 0U) {
        snprintf(vals[0], sizeof(vals[0]), "LỖI DHT");
        snprintf(vals[1], sizeof(vals[1]), "LỖI DHT");
    } else {
        snprintf(vals[0], sizeof(vals[0]), "--");
        snprintf(vals[1], sizeof(vals[1]), "--");
    }

    snprintf(vals[2], sizeof(vals[2]), "%s",
             model.net.wifi_ok ? model.net.ssid : "Chưa nối");
    snprintf(vals[3], sizeof(vals[3]), "%s",
             model.net.g4_ok ? model.net.operator_name : "Chưa có SIM");
    snprintf(vals[4], sizeof(vals[4]), "%s",
             gw_lost ? "--" : model.net.ip);
    snprintf(vals[5], sizeof(vals[5]), "%lu/%u ON \xE2\x80\xA2 %s",
             (unsigned long)online_cnt, (unsigned)HMI_NODE_COUNT,
             model.net.gw_buzzer_en ? "Còi BẬT" : "Còi TẮT");

    const lv_color_t base_c[6] = {p->val_t, p->val_h, p->val_v, p->val_kwh, p->val_a, p->val_w};
    const uint8_t dmasks[2] = {HMI_MASK_TEMP, HMI_MASK_HUM};
    for (uint32_t i = 0; i < 6; ++i) {
        lv_label_set_text(s_gw_lims[i], lims[i]);
        lv_label_set_text(s_gw_values[i], vals[i]);
        if (i < 2U) {
            const bool dht_err = !gw_lost && g->has_dht && ((g->status & HMI_ST_DHT_ERR) != 0U);
            const bool al = !gw_lost && g->has_dht && ((g->alarm_mask & dmasks[i]) != 0U);
            const lv_color_t c = dht_err ? p->purple :
                                 (al ? p->red : ((!gw_lost && g->has_dht) ? base_c[i] : p->muted));
            lv_obj_set_style_text_font(s_gw_values[i],
                                       dht_err ? &ui_font_vn_14 : &lv_font_montserrat_20, LV_PART_MAIN);
            set_txt_c(s_gw_values[i], c);
            style_box(s_gw_acc_bars[i], al ? p->red : base_c[i], al ? p->red : base_c[i], 0, 2);
            lv_obj_set_width(s_gw_fills[i], fills[i]);
            style_box(s_gw_fills[i], c, c, 0, 2);
        } else {
            const bool active_card = !gw_lost &&
                ((i == 2U && model.net.wifi_ok) || (i == 3U && model.net.g4_ok) ||
                 (i == 4U && net_ok) || (i == 5U));
            set_txt_c(s_gw_values[i], active_card ? base_c[i] : p->muted);
        }
    }

    char diag[64];
    struct tm now_tm = {0};
    const bool has_time = hmi_model_get_local_time(&now_tm);
    if (has_time) {
        char dstr[16];
        fmt_wday_date(&now_tm, dstr, sizeof(dstr));
        snprintf(diag, sizeof(diag), "%s \xE2\x80\xA2 DHT:%us \xE2\x80\xA2 %s",
                 hmi_net_mode_label(model.net.mode), (unsigned)l->period_s, dstr);
    } else {
        snprintf(diag, sizeof(diag), "Mạng: %s \xE2\x80\xA2 DHT:%us \xE2\x80\xA2 Chờ giờ",
                 hmi_net_mode_label(model.net.mode), (unsigned)l->period_s);
    }
    lv_label_set_text(s_gw_diag, diag);
    set_txt_c(s_gw_diag, p->sub);
    update_clock_pill(&s_gw_clk, p, gw_lost ? p->red : p->primary, &now_tm, has_time);

    const char *banner_txt =
        gw_lost                       ? "MẤT KẾT NỐI GATEWAY (UART2)" :
        (g->alarm_mask != 0U)         ? "TỦ GATEWAY VƯỢT NGƯỠNG - CẢNH BÁO!" :
        (g->warn_mask != 0U)          ? "TỦ GATEWAY GẦN NGƯỠNG - THEO DÕI" :
        ((g->status & HMI_ST_DHT_ERR) != 0U) ? "LỖI CẢM BIẾN DHT GATEWAY" :
        g->has_dht                    ? "GATEWAY ONLINE" :
                                        "GATEWAY ONLINE \xE2\x80\xA2 SẴN SÀNG CẢM BIẾN DHT";
    const lv_color_t b_bg =
        gw_lost                       ? p->red_bg :
        (g->alarm_mask != 0U)         ? p->red :
        (g->warn_mask != 0U)          ? p->amber_bg :
        ((g->status & HMI_ST_DHT_ERR) != 0U) ? p->purple_bg : p->green_bg;
    const lv_color_t b_bd =
        gw_lost                       ? p->red :
        (g->alarm_mask != 0U)         ? p->red :
        (g->warn_mask != 0U)          ? p->amber :
        ((g->status & HMI_ST_DHT_ERR) != 0U) ? p->purple : p->green;
    const lv_color_t b_fg =
        gw_lost                       ? p->red :
        (g->alarm_mask != 0U)         ? lv_color_white() :
        (g->warn_mask != 0U)          ? p->amber :
        ((g->status & HMI_ST_DHT_ERR) != 0U) ? p->purple : p->green;
    style_box(s_gw_alert_box, b_bg, b_bd, 2, 6);
    lv_label_set_text(s_gw_alert_lbl, banner_txt);
    set_txt_c(s_gw_alert_lbl, b_fg);
}

static void gw_set_refresh(void)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const ui_palette_t *p = ui_theme_palette(model.dark_theme);
    const hmi_gw_limits_t *l = &s_edit_gw_lim;

    char buf[24];
    snprintf(buf, sizeof(buf), "%u s", (unsigned)l->period_s);
    lv_label_set_text(s_gw_set_vals[0], buf);
    snprintf(buf, sizeof(buf), "%u \xC2\xB0""C", (unsigned)l->temp_max);
    lv_label_set_text(s_gw_set_vals[1], buf);
    snprintf(buf, sizeof(buf), "%u %%", (unsigned)l->hum_max);
    lv_label_set_text(s_gw_set_vals[2], buf);

    const bool en_t = (l->en_mask & HMI_MASK_TEMP) != 0U;
    const bool en_h = (l->en_mask & HMI_MASK_HUM) != 0U;
    const bool ens[2] = {en_t, en_h};
    for (uint32_t i = 0; i < 2; ++i) {
        lv_label_set_text(s_gw_set_en_lbl[i], ens[i] ? "BẬT" : "TẮT");
        style_outline_btn(s_gw_set_en[i],
                          ens[i] ? p->green_bg : p->card,
                          ens[i] ? p->green : p->divider,
                          ens[i] ? p->green : p->muted);
    }

    bool gw_bz_on = false, gw_snd = false;
    get_buzzer_state(&model, &gw_bz_on, NULL, &gw_snd, NULL);
    if (gw_snd) {
        lv_label_set_text(s_gw_set_bz_lbl, "CÒI GW: KÊU!");
        style_solid_btn(s_gw_set_bz_btn, p->red, lv_color_white());
    } else if (gw_bz_on) {
        lv_label_set_text(s_gw_set_bz_lbl, "CÒI GW: BẬT");
        style_outline_btn(s_gw_set_bz_btn, p->green_bg, p->green, p->green);
    } else {
        lv_label_set_text(s_gw_set_bz_lbl, "CÒI GW: TẮT");
        style_outline_btn(s_gw_set_bz_btn, p->card, p->divider, p->muted);
    }

    if (s_gw_saved_flash) {
        lv_label_set_text(lv_obj_get_child(s_gw_set_save_btn, 0), "ĐÃ LƯU");
        style_solid_btn(s_gw_set_save_btn, p->green, model.dark_theme ? lv_color_black() : lv_color_white());
        style_box(s_gw_set_note_box, p->green_bg, p->green, 2, 6);
        lv_label_set_text(s_gw_set_note_lbl, "Đã lưu ngưỡng GW");
        set_txt_c(s_gw_set_note_lbl, p->green);
    } else {
        lv_label_set_text(lv_obj_get_child(s_gw_set_save_btn, 0), "LƯU");
        style_solid_btn(s_gw_set_save_btn, p->primary, p->primary_txt);
        style_box(s_gw_set_note_box, p->card, p->border, 2, 6);
        lv_label_set_text(s_gw_set_note_lbl, model.gw_env.has_dht ? "DHT GW đang chạy" : "Sẵn sàng gắn DHT");
        set_txt_c(s_gw_set_note_lbl, p->sub);
    }
}

static void alarm_log_refresh(void)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const ui_palette_t *p = ui_theme_palette(model.dark_theme);

    if (model.alarm_log_seq != s_log_last_seq) {
        s_log_last_seq = model.alarm_log_seq;
        s_log_page = 0U; /* Co su kien moi hoac vua xoa -> tu ve Trang 1 */
    }

    const uint8_t cnt = hmi_model_get_alarm_log(s_log_view_buf, HMI_ALARM_LOG_MAX);
    const uint8_t total_pages = (cnt == 0U)
                                    ? 1U
                                    : (uint8_t)((cnt + UI_LOG_PAGE_ROWS - 1U) / UI_LOG_PAGE_ROWS);
    if (s_log_page >= total_pages) {
        s_log_page = (uint8_t)(total_pages - 1U);
    }

    char title[32];
    snprintf(title, sizeof(title), "CẢNH BÁO (%u/%u)", (unsigned)cnt, (unsigned)HMI_ALARM_LOG_MAX);
    lv_label_set_text(s_log_title, title);

    char gw_t_buf[24];
    if (model.gw_env.has_dht && (model.gw_env.status & HMI_ST_DHT_ERR) == 0U) {
        snprintf(gw_t_buf, sizeof(gw_t_buf), "GW %.1f\xC2\xB0""C", model.gw_env.temp_x10 / 10.0f);
    } else {
        snprintf(gw_t_buf, sizeof(gw_t_buf), "GW --\xC2\xB0""C");
    }
    lv_label_set_text(s_log_gw_temp, gw_t_buf);

    /* Danh gia tong quan MUC DO / TRANG THAI he thong cho cot ben phai (kieu M.CT09) */
    bool any_alarm = (model.gw_env.alarm_mask != 0U);
    bool any_warn  = (model.gw_env.warn_mask != 0U);
    bool any_err   = ((model.gw_env.status & HMI_ST_DHT_ERR) != 0U);
    bool any_on    = false;
    for (uint32_t i = 0; i < HMI_NODE_COUNT; ++i) {
        const hmi_node_state_t st = model.nodes[i].state;
        if (st == HMI_NODE_ALARM) any_alarm = true;
        else if (st == HMI_NODE_WARNING) any_warn = true;
        else if (st == HMI_NODE_SENSOR_ERR) any_err = true;
        if (st == HMI_NODE_ONLINE || st == HMI_NODE_WARNING || st == HMI_NODE_ALARM) any_on = true;
    }

    const lv_color_t qual_c = (any_alarm || any_err) ? p->red : (any_warn ? p->amber : p->green);
    const char *qual_txt = any_alarm ? "CẢNH BÁO" : (any_err ? "LỖI CB" : (any_warn ? "GẦN NG." : "GOOD"));
    const uint8_t segs_on = any_alarm ? 5U : (any_err ? 2U : (any_warn ? 3U : 5U));
    lv_label_set_text(s_log_qual_val, qual_txt);
    set_txt_c(s_log_qual_val, qual_c);
    for (uint32_t s = 0; s < 5; ++s) {
        const lv_color_t sc = (s < segs_on) ? qual_c : p->track;
        style_box(s_log_q_segs[s], sc, sc, 0, 1);
    }

    char cnt_buf[8];
    snprintf(cnt_buf, sizeof(cnt_buf), "%02u", (unsigned)cnt);
    lv_label_set_text(s_log_cnt_val, cnt_buf);
    if (any_alarm) {
        style_box(s_log_cnt_box, p->red, p->red, 0, 4);
        set_txt_c(s_log_cnt_val, lv_color_white());
    } else {
        style_box(s_log_cnt_box, lv_color_hex(0xF1F5F9), p->border, 1, 4);
        set_txt_c(s_log_cnt_val, lv_color_hex(0x0F172A));
    }

    const bool gw_lost = (model.net.state == HMI_NET_GW_LOST);
    const char *st_txt = gw_lost ? "LOST GW" : (any_alarm ? "ALARM!" : (any_on ? "RUNNING" : "STANDBY"));
    const lv_color_t st_c = (gw_lost || any_alarm) ? p->red : (any_on ? lv_color_hex(0x22D3EE) : p->amber);
    lv_label_set_text(s_log_state_val, st_txt);
    set_txt_c(s_log_state_val, st_c);

    lv_obj_set_hidden(s_log_empty_lbl, cnt > 0U);
    const uint32_t page_start = (uint32_t)s_log_page * UI_LOG_PAGE_ROWS;
    for (uint32_t i = 0; i < UI_LOG_PAGE_ROWS; ++i) {
        const uint32_t idx = page_start + i;
        if (idx < cnt) {
            const hmi_alarm_log_entry_t *e = &s_log_view_buf[idx];
            lv_obj_set_hidden(s_log_rows[i], false);

            char src_buf[8];
            if (e->source_id == 0U) snprintf(src_buf, sizeof(src_buf), "GW");
            else snprintf(src_buf, sizeof(src_buf), "N%02u", (unsigned)e->source_id);
            lv_label_set_text(s_log_src_lbls[i], src_buf);

            /* Bo tien to "N01: " hoac "GW: " vi da co cot Nguon rieng */
            const char *msg_body = e->text;
            const char *colon = strstr(e->text, ": ");
            if (colon != NULL && (size_t)(colon - e->text) <= 5U) {
                msg_body = colon + 2;
            }
            lv_label_set_text(s_log_msg_lbls[i], msg_body);

            char dt_buf[80];
            if (e->epoch_s > 0LL) {
                time_t t = (time_t)e->epoch_s;
                struct tm tm_loc = {0};
                localtime_r(&t, &tm_loc);
                snprintf(dt_buf, sizeof(dt_buf), "%02d/%02d/%04d  %02d:%02d:%02d",
                         tm_loc.tm_mday, tm_loc.tm_mon + 1, tm_loc.tm_year + 1900,
                         tm_loc.tm_hour, tm_loc.tm_min, tm_loc.tm_sec);
            } else {
                snprintf(dt_buf, sizeof(dt_buf), "--/--/----  --:--:--");
            }
            lv_label_set_text(s_log_ts_lbls[i], dt_buf);

            const lv_color_t sev_c =
                (e->severity == HMI_LOG_SEV_ALARM)   ? p->red :
                (e->severity == HMI_LOG_SEV_OFFLINE) ? p->purple :
                (e->severity == HMI_LOG_SEV_WARN)    ? p->amber : p->green;
            style_box(s_log_bars[i], sev_c, sev_c, 0, 0);
            set_txt_c(s_log_src_lbls[i], sev_c);
            set_txt_c(s_log_msg_lbls[i], (e->severity == HMI_LOG_SEV_INFO) ? p->green : sev_c);
        } else {
            lv_obj_set_hidden(s_log_rows[i], true);
        }
    }

    char pg_buf[24];
    snprintf(pg_buf, sizeof(pg_buf), "Tr %u/%u", (unsigned)(s_log_page + 1U), (unsigned)total_pages);
    lv_label_set_text(s_log_page_lbl, pg_buf);
    const bool can_prev = (s_log_page > 0U);
    const bool can_next = ((uint8_t)(s_log_page + 1U) < total_pages);
    style_outline_btn(s_log_prev_btn, p->btn_bg, can_prev ? p->primary : p->border, can_prev ? p->text : p->muted);
    style_outline_btn(s_log_next_btn, p->btn_bg, can_next ? p->primary : p->border, can_next ? p->text : p->muted);
}

static void energy_refresh(void)
{
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    const ui_palette_t *p = ui_theme_palette(model.dark_theme);

    hmi_energy_7d_t eng;
    hmi_model_get_energy_7d(&eng);

    const char *src_btn_txt[5] = {"TỔNG", "N01", "N02", "N03", "N04"};
    const char *src_sub_txt[5] = {"Tổng 4 Node", "Node 01", "Node 02", "Node 03", "Node 04"};
    const uint8_t src = (s_eng_src <= HMI_NODE_COUNT) ? s_eng_src : 0U;
    lv_label_set_text(lv_obj_get_child(s_eng_src_btn, 0), src_btn_txt[src]);

    char sub_buf[48];
    snprintf(sub_buf, sizeof(sub_buf), "kWh/ngày - %s", src_sub_txt[src]);
    lv_label_set_text(s_eng_sub_lbl, sub_buf);

    uint32_t day_wh[HMI_ENERGY_DAYS] = {0};
    uint32_t max_wh = 0U;
    uint32_t sum_wh = 0U;
    for (uint8_t d = 0U; d < HMI_ENERGY_DAYS; ++d) {
        uint32_t w = 0U;
        if (src == 0U) {
            for (uint8_t n = 0U; n < HMI_NODE_COUNT; ++n) w += eng.days[d].wh[n];
        } else {
            w = eng.days[d].wh[src - 1U];
        }
        day_wh[d] = w;
        sum_wh += w;
        if (w > max_wh) max_wh = w;
    }

    uint32_t scale_wh = 1000U; /* Mac dinh truc Y = 1.0 kWh */
    if (max_wh > 1000U) {
        /* Lam tron len boi so 500 Wh (0.5 kWh) */
        scale_wh = ((max_wh + 499U) / 500U) * 500U;
    }

    char y_buf[16];
    snprintf(y_buf, sizeof(y_buf), "%.1f", scale_wh / 1000.0f);
    lv_label_set_text(s_eng_ytick[0], y_buf);
    snprintf(y_buf, sizeof(y_buf), "%.1f", scale_wh / 2000.0f);
    lv_label_set_text(s_eng_ytick[1], y_buf);
    lv_label_set_text(s_eng_ytick[2], "0.0");

    /* Ve 7 cot dung trong vung y=38..170 (chieu cao toi da 132 px) */
    const int32_t base_y = 170;
    const int32_t max_h = 132;
    for (uint8_t d = 0U; d < HMI_ENERGY_DAYS; ++d) {
        int32_t bh = 3;
        if (day_wh[d] > 0U) {
            bh = (int32_t)(((uint64_t)day_wh[d] * (uint64_t)max_h) / (uint64_t)scale_wh);
            if (bh < 4) bh = 4;
            if (bh > max_h) bh = max_h;
        }
        const int32_t bx = 38 + (int32_t)d * 26;
        const int32_t by = base_y - bh;
        lv_obj_set_pos(s_eng_bars[d], bx, by);
        lv_obj_set_size(s_eng_bars[d], 16, bh);
        const lv_color_t bc = (d == HMI_ENERGY_DAYS - 1U) ? p->val_kwh : p->primary;
        style_box(s_eng_bars[d], bc, bc, 0, 2);

        char v_buf[16];
        if (day_wh[d] == 0U && d < HMI_ENERGY_DAYS - 1U) {
            v_buf[0] = '\0';
        } else if (day_wh[d] < 10000U) {
            snprintf(v_buf, sizeof(v_buf), "%.2f", day_wh[d] / 1000.0f);
        } else {
            snprintf(v_buf, sizeof(v_buf), "%.1f", day_wh[d] / 1000.0f);
        }
        lv_label_set_text(s_eng_bar_vals[d], v_buf);
        lv_obj_set_pos(s_eng_bar_vals[d], bx - 6, by - 14);

        char d_buf[12];
        const uint32_t ymd = eng.days[d].yyyymmdd;
        if (ymd > 20000000U) {
            snprintf(d_buf, sizeof(d_buf), "%02lu", (unsigned long)(ymd % 100U));
        } else {
            snprintf(d_buf, sizeof(d_buf), "D%u", (unsigned)(d + 1U));
        }
        lv_label_set_text(s_eng_bar_days[d], d_buf);
    }

    char foot_buf[48];
    const uint32_t y0 = eng.days[0].yyyymmdd;
    const uint32_t y6 = eng.days[HMI_ENERGY_DAYS - 1U].yyyymmdd;
    if (y0 > 20000000U && y6 > 20000000U) {
        snprintf(foot_buf, sizeof(foot_buf), "%02lu/%02lu/%04lu -> %02lu/%02lu/%04lu",
                 (unsigned long)(y0 % 100U), (unsigned long)((y0 / 100U) % 100U), (unsigned long)(y0 / 10000U),
                 (unsigned long)(y6 % 100U), (unsigned long)((y6 / 100U) % 100U), (unsigned long)(y6 / 10000U));
    } else {
        snprintf(foot_buf, sizeof(foot_buf), "Tự lưu NVS - Chờ đồng bộ ngày giờ");
    }
    lv_label_set_text(s_eng_foot_lbl, foot_buf);

    /* 3 o thong ke ben phai: HOM NAY / TONG 7 NGAY / TICH LUY PZEM */
    uint32_t cum_wh = 0U;
    if (src == 0U) {
        for (uint8_t n = 0U; n < HMI_NODE_COUNT; ++n) cum_wh += eng.cum_wh[n];
    } else {
        cum_wh = eng.cum_wh[src - 1U];
    }
    const uint32_t today_wh = day_wh[HMI_ENERGY_DAYS - 1U];

    char sv[24], ss[32];
    snprintf(sv, sizeof(sv), "%.2f", today_wh / 1000.0f);
    lv_label_set_text(s_eng_stat_vals[0], sv);
    set_txt_c(s_eng_stat_vals[0], p->val_kwh);
    lv_label_set_text(s_eng_stat_subs[0], "kWh hôm nay");

    snprintf(sv, sizeof(sv), "%.2f", sum_wh / 1000.0f);
    lv_label_set_text(s_eng_stat_vals[1], sv);
    snprintf(ss, sizeof(ss), "TB %.2f/ng", (sum_wh / 1000.0f) / 7.0f);
    lv_label_set_text(s_eng_stat_subs[1], ss);

    snprintf(sv, sizeof(sv), "%.2f", cum_wh / 1000.0f);
    lv_label_set_text(s_eng_stat_vals[2], sv);
    snprintf(ss, sizeof(ss), "kWh - %s", src_btn_txt[src]);
    lv_label_set_text(s_eng_stat_subs[2], ss);
}

/* Chi cap nhat dung nhan dong ho khi giay tang (khong ve lai 40 widget card/tile thua moi giay) */
static void ui_clock_only_refresh(lv_obj_t *active)
{
    static hmi_model_t sm;
    hmi_model_get_snapshot(&sm);
    struct tm now_tm = {0};
    if (!hmi_model_get_local_time(&now_tm)) {
        return;
    }

    const ui_palette_t *p = ui_theme_palette(sm.dark_theme);
    if (active == s_home) {
        home_update_clock_widgets(&sm, p, &now_tm, true);
    } else if (active == s_detail) {
        const hmi_node_t *nd = &sm.nodes[s_active_node];
        char dstr[16], diag[48];
        fmt_wday_date(&now_tm, dstr, sizeof(dstr));
        snprintf(diag, sizeof(diag), "RF:%d \xE2\x80\xA2 %s",
                 nd->has_rf ? (int)nd->rssi : 0, dstr);
        lv_label_set_text(s_detail_diag, diag);
        update_clock_pill(&s_detail_clk, p, p->primary, &now_tm, true);
    } else if (active == s_node_set && s_node_set_page == 1U) {
        char dstr[16], hdr_buf[36];
        fmt_wday_date(&now_tm, dstr, sizeof(dstr));
        snprintf(hdr_buf, sizeof(hdr_buf), "ĐÈN \xE2\x80\xA2 %s", dstr);
        lv_label_set_text(s_rly_title, hdr_buf);
        update_clock_pill(&s_rly_clk, p, p->primary, &now_tm, true);
    } else if (active == s_net_set) {
        char dstr[16], line2[64];
        fmt_wday_date(&now_tm, dstr, sizeof(dstr));
        snprintf(line2, sizeof(line2), "MQTT: %s \xE2\x80\xA2 %s",
                 sm.net.mqtt_ok ? "OK" : (sm.net.mqtt_en ? "Chờ" : "Tắt"), dstr);
        lv_label_set_text(s_net_info_line2, line2);
        update_clock_pill(&s_net_clk, p, p->primary, &now_tm, true);
    } else if (active == s_gw_info) {
        char dstr[16], diag[64];
        fmt_wday_date(&now_tm, dstr, sizeof(dstr));
        snprintf(diag, sizeof(diag), "%s \xE2\x80\xA2 DHT:%us \xE2\x80\xA2 %s",
                 hmi_net_mode_label(sm.net.mode), (unsigned)sm.gw_env.limits.period_s, dstr);
        lv_label_set_text(s_gw_diag, diag);
        const bool gw_lost = (sm.net.state == HMI_NET_GW_LOST);
        update_clock_pill(&s_gw_clk, p, gw_lost ? p->red : p->primary, &now_tm, true);
    }
}

static void ui_refresh_cb(lv_timer_t *timer)
{
    static uint32_t s_last_rev = 0U;
    static lv_obj_t *s_last_screen = NULL;
    static uint8_t s_last_node = 0xFFU;
    static time_t s_last_clock_sec = 0;
    static hmi_model_t s_ss_model;
    (void)timer;

    /* Tu dong giam sang man hinh (Screen Saver): 2 phut khong cham -> ha 15%, cham vao sang lai ngay */
    {
        hmi_model_get_snapshot(&s_ss_model);
        const uint32_t idle_ms = lv_display_get_inactive_time(NULL);
        const bool keep_awake = s_ss_model.net.gw_buzzer_sounding || !lv_obj_is_hidden(s_cal_panel);
        if (!s_screen_dimmed && !keep_awake && idle_ms >= UI_SCREEN_DIM_MS) {
            s_screen_dimmed = true;
            if (s_ss_model.brightness_pct > UI_SCREEN_DIM_PCT) {
                bsp_lcd_set_brightness(UI_SCREEN_DIM_PCT);
            }
        } else if (s_screen_dimmed && (keep_awake || idle_ms < UI_SCREEN_DIM_MS)) {
            s_screen_dimmed = false;
            bsp_lcd_set_brightness(s_ss_model.brightness_pct);
        }
    }

    lv_obj_t *active = lv_screen_active();
    const uint32_t rev = hmi_model_get_revision();
    const bool save_banner_expired = (active == s_node_set && s_save_state >= 2U &&
                                      (uint32_t)(lv_tick_get() - s_save_ts_ms) >= 3500U);
    if (save_banner_expired) {
        s_save_state = 0U;
    }
    const bool gw_save_expired = (active == s_gw_set && s_gw_saved_flash &&
                                  (uint32_t)(lv_tick_get() - s_gw_save_ts_ms) >= 2500U);
    if (gw_save_expired) {
        s_gw_saved_flash = false;
    }

    bool clock_ticked = false;
    if (active == s_home || active == s_detail || active == s_net_set || active == s_gw_info ||
        (active == s_node_set && s_node_set_page == 1U)) {
        const time_t now_s = time(NULL);
        if ((int64_t)now_s >= 1700000000LL && now_s != s_last_clock_sec) {
            s_last_clock_sec = now_s;
            clock_ticked = true;
        }
    }

    const bool full_dirty = save_banner_expired || gw_save_expired ||
                            (rev != s_last_rev) || (active != s_last_screen) ||
                            (s_active_node != s_last_node);
    if (!full_dirty) {
        if (clock_ticked) {
            ui_clock_only_refresh(active);
        }
        return;
    }
    s_last_rev = rev;
    s_last_screen = active;
    s_last_node = s_active_node;

    apply_theme(false);
    if (active == s_home) home_refresh();
    else if (active == s_detail) detail_refresh();
    else if (active == s_node_set) node_set_refresh();
    else if (active == s_net_set) net_set_refresh();
    else if (active == s_gw_info) gw_info_refresh();
    else if (active == s_gw_set) gw_set_refresh();
    else if (active == s_alarm_log) alarm_log_refresh();
    else if (active == s_energy) energy_refresh();
}

/* =========================================================================
 * Screen Builders (High-Contrast 320 x 240 ILI9341 LVGL)
 * ========================================================================= */
static void style_screen(lv_obj_t *scr)
{
    lv_obj_set_style_pad_all(scr, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(scr, &ui_font_vn_14, LV_PART_MAIN);
    lv_obj_set_scrollable(scr, false);
}

static void build_home(void)
{
    s_home = lv_screen_active();
    style_screen(s_home);

    /* Topbar (0..26) */
    s_home_top = make_panel(s_home, 0, 0, 320, 26, 0);
    s_home_net_dot = make_panel(s_home_top, 6, 8, 10, 10, 5);
    s_home_wifi_ico = lv_label_create(s_home_top);
    lv_label_set_text(s_home_wifi_ico, LV_SYMBOL_WIFI);
    lv_obj_set_pos(s_home_wifi_ico, 20, 4);
    lv_obj_set_style_text_font(s_home_wifi_ico, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_hidden(s_home_wifi_ico, true);

    s_home_mq_pill = make_panel(s_home_top, 41, 4, 28, 17, 5);
    s_home_mq_lbl = lv_label_create(s_home_mq_pill);
    lv_obj_set_style_text_font(s_home_mq_lbl, &ui_font_vn_12, LV_PART_MAIN);
    lv_obj_center(s_home_mq_lbl);

    s_home_status = lv_label_create(s_home_top);
    lv_obj_set_pos(s_home_status, 73, 5);
    lv_obj_set_width(s_home_status, 91);
    lv_label_set_long_mode(s_home_status, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(s_home_status, &ui_font_vn_12, LV_PART_MAIN);

    make_clock_pill(&s_home_clk, s_home_top, 166, 3, 94, 20);

    s_home_theme_btn = make_btn(s_home_top, "SÁNG", 264, 2, 52, 21, &ui_font_vn_14);
    s_home_theme_lbl = lv_obj_get_child(s_home_theme_btn, 0);
    lv_obj_add_event_cb(s_home_theme_btn, theme_cb, LV_EVENT_CLICKED, NULL);

    /* 2x2 Grid of 4 Node Cards (each 155x88, bold Montserrat 16 values!) */
    for (uint32_t i = 0; i < HMI_NODE_COUNT; ++i) {
        const int32_t cx = 3 + (int32_t)(i % 2U) * 159;
        const int32_t cy = 29 + (int32_t)(i / 2U) * 91;

        lv_obj_t *card = lv_button_create(s_home);
        lv_obj_set_pos(card, cx, cy);
        lv_obj_set_size(card, 155, 88);
        lv_obj_set_scrollable(card, false);
        lv_obj_add_event_cb(card, open_detail_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        s_home_cards[i] = card;

        s_home_strips[i] = make_panel(card, 2, 2, 151, 3, 1);
        lv_obj_set_clickable(s_home_strips[i], false);

        s_home_badges[i] = make_panel(card, 4, 6, 34, 17, 4);
        lv_obj_set_clickable(s_home_badges[i], false);
        s_home_badge_lbls[i] = lv_label_create(s_home_badges[i]);
        char nid[8];
        snprintf(nid, sizeof(nid), "N%02lu", (unsigned long)(i + 1U));
        lv_label_set_text(s_home_badge_lbls[i], nid);
        lv_obj_set_style_text_font(s_home_badge_lbls[i], &lv_font_montserrat_14, LV_PART_MAIN);
        lv_obj_center(s_home_badge_lbls[i]);

        /* Icon Bong Den (24x19): bong tron + dui den + 3 tia sang */
        lv_obj_t *lbox = lv_obj_create(card);
        lv_obj_set_pos(lbox, 43, 4);
        lv_obj_set_size(lbox, 24, 19);
        lv_obj_set_style_bg_opa(lbox, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_border_width(lbox, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_all(lbox, 0, LV_PART_MAIN);
        lv_obj_set_scrollable(lbox, false);
        lv_obj_set_clickable(lbox, false);
        s_home_lamp_box[i] = lbox;

        s_home_lamp_bulbs[i] = make_panel(lbox, 7, 4, 10, 10, LV_RADIUS_CIRCLE);
        lv_obj_set_clickable(s_home_lamp_bulbs[i], false);
        s_home_lamp_bases[i] = make_panel(lbox, 9, 14, 6, 3, 1);
        lv_obj_set_clickable(s_home_lamp_bases[i], false);

        const int32_t rx[3] = {11, 2, 19};
        const int32_t ry[3] = {0, 6, 6};
        const int32_t rw[3] = {2, 3, 3};
        const int32_t rh[3] = {3, 2, 2};
        const lv_color_t yellow = lv_color_hex(0xFACC15);
        for (uint32_t r = 0; r < 3; ++r) {
            s_home_lamp_rays[i][r] = make_panel(lbox, rx[r], ry[r], rw[r], rh[r], 1);
            style_box(s_home_lamp_rays[i][r], yellow, yellow, 0, 1);
            lv_obj_set_clickable(s_home_lamp_rays[i][r], false);
            lv_obj_set_hidden(s_home_lamp_rays[i][r], true);
        }

        s_home_st_dots[i] = make_panel(card, 74, 10, 9, 9, 5);
        lv_obj_set_clickable(s_home_st_dots[i], false);

        s_home_st_pills[i] = make_panel(card, 85, 6, 64, 17, 5);
        lv_obj_set_clickable(s_home_st_pills[i], false);
        s_home_st_lbls[i] = lv_label_create(s_home_st_pills[i]);
        lv_obj_set_style_text_font(s_home_st_lbls[i], &ui_font_vn_12, LV_PART_MAIN);
        lv_obj_center(s_home_st_lbls[i]);

        /* 4 metric sub-tiles: 0=Volt, 1=Amp, 2=Watt, 3=Temp (each 72x28) */
        for (uint32_t m = 0; m < 4; ++m) {
            const int32_t mx = 4 + (int32_t)(m % 2U) * 75;
            const int32_t my = 26 + (int32_t)(m / 2U) * 30;
            lv_obj_t *tile = make_panel(card, mx, my, 72, 28, 4);
            lv_obj_set_clickable(tile, false);
            s_home_tiles[i][m] = tile;

            lv_obj_t *bar = make_panel(tile, 2, 3, 4, 22, 1);
            lv_obj_set_clickable(bar, false);
            s_home_tile_bars[i][m] = bar;

            lv_obj_t *val = lv_label_create(tile);
            lv_obj_set_pos(val, 7, 5);
            lv_obj_set_width(val, 63);
            lv_obj_set_style_text_align(val, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
            lv_obj_set_style_text_font(val, &lv_font_montserrat_16, LV_PART_MAIN);
            lv_obj_set_clickable(val, false);
            s_home_tile_vals[i][m] = val;
        }
    }

    /* Bottom bar (212..240): CANH BAO | kWh | GATEWAY | CAI DAT */
    s_home_bot = make_panel(s_home, 0, 212, 320, 28, 0);
    s_home_sum_pill = make_panel(s_home_bot, 3, 4, 116, 21, 5);
    lv_obj_set_clickable(s_home_sum_pill, true);
    lv_obj_add_event_cb(s_home_sum_pill, open_alarm_log_cb, LV_EVENT_CLICKED, NULL);
    s_home_sum_lbl = lv_label_create(s_home_sum_pill);
    lv_obj_set_style_text_font(s_home_sum_lbl, &ui_font_vn_12, LV_PART_MAIN);
    lv_obj_set_clickable(s_home_sum_lbl, false);
    lv_obj_center(s_home_sum_lbl);

    s_home_kwh_btn = make_btn(s_home_bot, "kWh", 122, 4, 48, 21, &ui_font_vn_14);
    lv_obj_add_event_cb(s_home_kwh_btn, open_energy_cb, LV_EVENT_CLICKED, NULL);

    s_home_gw_btn = make_btn(s_home_bot, "GATEWAY", 173, 4, 70, 21, &ui_font_vn_12);
    lv_obj_add_event_cb(s_home_gw_btn, open_gw_info_cb, LV_EVENT_CLICKED, NULL);

    s_home_cfg_btn = make_btn(s_home_bot, "CÀI ĐẶT", 246, 4, 71, 21, &ui_font_vn_12);
    lv_obj_add_event_cb(s_home_cfg_btn, open_net_set_cb, LV_EVENT_CLICKED, NULL);
}

static void detail_build(void)
{
    s_detail = lv_obj_create(NULL);
    style_screen(s_detail);

    s_detail_top = make_panel(s_detail, 0, 0, 320, 30, 0);
    s_detail_nav_btns[0] = make_btn(s_detail_top, "< BACK", 2, 2, 58, 25, &lv_font_montserrat_14);
    lv_obj_add_event_cb(s_detail_nav_btns[0], open_home_cb, LV_EVENT_CLICKED, NULL);
    s_detail_nav_btns[1] = make_btn(s_detail_top, "-", 62, 2, 20, 25, &lv_font_montserrat_16);
    lv_obj_add_event_cb(s_detail_nav_btns[1], node_prev_cb, LV_EVENT_CLICKED, NULL);
    s_detail_nav_btns[2] = make_btn(s_detail_top, "+", 84, 2, 20, 25, &lv_font_montserrat_16);
    lv_obj_add_event_cb(s_detail_nav_btns[2], node_next_cb, LV_EVENT_CLICKED, NULL);

    s_detail_title = lv_label_create(s_detail_top);
    lv_obj_set_pos(s_detail_title, 107, 6);
    lv_obj_set_width(s_detail_title, 72);
    lv_label_set_long_mode(s_detail_title, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_detail_title, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_detail_title, &lv_font_montserrat_14, LV_PART_MAIN);

    s_detail_st_dot = make_panel(s_detail_top, 181, 11, 8, 8, 4);

    s_detail_st_pill = make_panel(s_detail_top, 191, 4, 56, 21, 5);
    s_detail_st_lbl = lv_label_create(s_detail_st_pill);
    lv_obj_set_style_text_font(s_detail_st_lbl, &ui_font_vn_12, LV_PART_MAIN);
    lv_obj_center(s_detail_st_lbl);

    s_detail_set_btn = make_btn(s_detail_top, "SETTING", 250, 2, 68, 25, &lv_font_montserrat_14);
    lv_obj_add_event_cb(s_detail_set_btn, open_node_set_cb, LV_EVENT_CLICKED, NULL);

    const char *captions[6] = {"ĐIỆN ÁP", "DÒNG ĐIỆN", "CÔNG SUẤT",
                               "ĐIỆN NĂNG", "NHIỆT ĐỘ", "ĐỘ ẨM"};
    for (uint32_t i = 0; i < 6; ++i) {
        const int32_t x = 4 + (int32_t)(i % 2U) * 158;
        const int32_t y = 34 + (int32_t)(i / 2U) * 53;
        s_detail_cards[i] = make_panel(s_detail, x, y, 154, 49, 6);
        s_detail_acc_bars[i] = make_panel(s_detail_cards[i], 2, 4, 4, 41, 2);

        s_detail_caps[i] = lv_label_create(s_detail_cards[i]);
        lv_label_set_text(s_detail_caps[i], captions[i]);
        lv_obj_set_pos(s_detail_caps[i], 8, 1);
        lv_obj_set_style_text_font(s_detail_caps[i], &ui_font_vn_14, LV_PART_MAIN);

        s_detail_lims[i] = lv_label_create(s_detail_cards[i]);
        lv_obj_set_pos(s_detail_lims[i], 96, 3);
        lv_obj_set_width(s_detail_lims[i], 52);
        lv_obj_set_style_text_align(s_detail_lims[i], LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
        lv_obj_set_style_text_font(s_detail_lims[i], &lv_font_montserrat_12, LV_PART_MAIN);

        s_detail_values[i] = lv_label_create(s_detail_cards[i]);
        lv_obj_set_pos(s_detail_values[i], 10, 18);
        lv_obj_set_width(s_detail_values[i], 138);
        lv_obj_set_style_text_font(s_detail_values[i], &lv_font_montserrat_20, LV_PART_MAIN);

        s_detail_tracks[i] = make_panel(s_detail_cards[i], 10, 41, 134, 5, 2);
        s_detail_fills[i] = make_panel(s_detail_tracks[i], 0, 0, 0, 5, 2);
    }

    s_detail_diag = lv_label_create(s_detail);
    lv_obj_set_pos(s_detail_diag, 5, 193);
    lv_obj_set_width(s_detail_diag, 110);
    lv_label_set_long_mode(s_detail_diag, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(s_detail_diag, &ui_font_vn_12, LV_PART_MAIN);

    make_clock_pill(&s_detail_clk, s_detail, 118, 190, 96, 19);

    s_detail_lamp_pill = make_panel(s_detail, 222, 190, 94, 19, 5);
    lv_obj_set_clickable(s_detail_lamp_pill, true);
    lv_obj_add_event_cb(s_detail_lamp_pill, open_node_lamp_set_cb, LV_EVENT_CLICKED, NULL);
    s_detail_lamp_dot = make_panel(s_detail_lamp_pill, 6, 5, 8, 8, 4);
    lv_obj_set_clickable(s_detail_lamp_dot, false);
    s_detail_lamp_lbl = lv_label_create(s_detail_lamp_pill);
    lv_obj_set_pos(s_detail_lamp_lbl, 17, 2);
    lv_obj_set_width(s_detail_lamp_lbl, 73);
    lv_label_set_long_mode(s_detail_lamp_lbl, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_detail_lamp_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_detail_lamp_lbl, &ui_font_vn_12, LV_PART_MAIN);
    lv_obj_set_clickable(s_detail_lamp_lbl, false);

    s_detail_alert_box = make_panel(s_detail, 4, 211, 312, 26, 6);
    lv_obj_set_clickable(s_detail_alert_box, true);
    lv_obj_add_event_cb(s_detail_alert_box, open_alarm_log_cb, LV_EVENT_CLICKED, NULL);
    s_detail_alert_lbl = lv_label_create(s_detail_alert_box);
    lv_obj_set_width(s_detail_alert_lbl, 304);
    lv_label_set_long_mode(s_detail_alert_lbl, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_detail_alert_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_detail_alert_lbl, &ui_font_vn_12, LV_PART_MAIN);
    lv_obj_set_clickable(s_detail_alert_lbl, false);
    lv_obj_center(s_detail_alert_lbl);
}

static void node_set_build(void)
{
    s_node_set = lv_obj_create(NULL);
    style_screen(s_node_set);
    lv_obj_add_event_cb(s_node_set, node_set_gesture_cb, LV_EVENT_GESTURE, NULL);

    /* Topbar co dinh (y=0..28) cho ca Trang 1 va Trang 2 */
    s_node_top = make_panel(s_node_set, 0, 0, 320, 28, 0);
    s_node_nav_btns[0] = make_btn(s_node_top, "< BACK", 2, 2, 58, 23, &lv_font_montserrat_14);
    lv_obj_add_event_cb(s_node_nav_btns[0], open_home_cb, LV_EVENT_CLICKED, NULL);
    s_node_nav_btns[1] = make_btn(s_node_top, "-", 62, 2, 20, 23, &lv_font_montserrat_16);
    lv_obj_add_event_cb(s_node_nav_btns[1], node_prev_cb, LV_EVENT_CLICKED, NULL);
    s_node_nav_btns[2] = make_btn(s_node_top, "+", 84, 2, 20, 23, &lv_font_montserrat_16);
    lv_obj_add_event_cb(s_node_nav_btns[2], node_next_cb, LV_EVENT_CLICKED, NULL);

    s_node_title = lv_label_create(s_node_top);
    lv_obj_set_pos(s_node_title, 106, 5);
    lv_obj_set_width(s_node_title, 110);
    lv_label_set_long_mode(s_node_title, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_node_title, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_node_title, &ui_font_vn_14, LV_PART_MAIN);

    s_node_rst_btn = make_btn(s_node_top, "RST", 218, 2, 44, 23, &lv_font_montserrat_14);
    lv_obj_add_event_cb(s_node_rst_btn, node_restore_cb, LV_EVENT_CLICKED, NULL);

    s_node_save_btn = make_btn(s_node_top, "LƯU", 265, 2, 53, 23, &ui_font_vn_12);
    lv_obj_add_event_cb(s_node_save_btn, node_save_cb, LV_EVENT_CLICKED, NULL);

    /* ---- Trang 1/2 (y=28..211): Nguong canh bao & Coi ---- */
    s_node_p1 = make_panel(s_node_set, 0, 28, 320, 183, 0);
    lv_obj_add_flag(s_node_p1, LV_OBJ_FLAG_GESTURE_BUBBLE);

    const char *names[6] = {"Chu kỳ", "Điện áp", "Dòng",
                            "Công suất", "Nhiệt độ", "Độ ẩm"};
    const intptr_t minus[6] = {-1001, -250, -10, -50, -1, -85};
    const intptr_t plus[6]  = { 1001,  250,  10,  50,  1,  85};

    for (uint32_t i = 0; i < 6; ++i) {
        const int32_t x = 4 + (int32_t)(i % 2U) * 158;
        const int32_t y = 3 + (int32_t)(i / 2U) * 47;
        s_node_rows[i] = make_panel(s_node_p1, x, y, 154, 44, 6);
        lv_obj_add_flag(s_node_rows[i], LV_OBJ_FLAG_GESTURE_BUBBLE);

        s_node_names[i] = lv_label_create(s_node_rows[i]);
        lv_label_set_text(s_node_names[i], names[i]);
        lv_obj_set_pos(s_node_names[i], 4, 3);
        lv_obj_set_width(s_node_names[i], 68);
        lv_label_set_long_mode(s_node_names[i], LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_font(s_node_names[i], &ui_font_vn_12, LV_PART_MAIN);

        s_node_values[i] = lv_label_create(s_node_rows[i]);
        lv_obj_set_pos(s_node_values[i], 4, 20);
        lv_obj_set_width(s_node_values[i], 68);
        lv_obj_set_style_text_font(s_node_values[i], &lv_font_montserrat_16, LV_PART_MAIN);

        s_node_minus_btns[i] = make_btn(s_node_rows[i], "-", 72, 8, 22, 28, &lv_font_montserrat_16);
        lv_obj_add_event_cb(s_node_minus_btns[i], node_step_cb, LV_EVENT_CLICKED, (void *)minus[i]);
        s_node_plus_btns[i] = make_btn(s_node_rows[i], "+", 96, 8, 22, 28, &lv_font_montserrat_16);
        lv_obj_add_event_cb(s_node_plus_btns[i], node_step_cb, LV_EVENT_CLICKED, (void *)plus[i]);

        if (i > 0U) {
            s_node_en_btns[i - 1U] = make_btn(s_node_rows[i], "BẬT", 120, 8, 30, 28, &ui_font_vn_12);
            s_node_en_lbls[i - 1U] = lv_obj_get_child(s_node_en_btns[i - 1U], 0);
            lv_obj_add_event_cb(s_node_en_btns[i - 1U], node_enable_cb, LV_EVENT_CLICKED,
                                (void *)(intptr_t)(1U << (i - 1U)));
        }
    }

    s_bz_node_btn = make_btn(s_node_p1, "CÒI NODE: BẬT", 4, 146, 154, 33, &ui_font_vn_12);
    s_bz_node_lbl = lv_obj_get_child(s_bz_node_btn, 0);
    lv_obj_add_event_cb(s_bz_node_btn, node_buzzer_cb, LV_EVENT_CLICKED, (void *)0);

    s_bz_gw_btn = make_btn(s_node_p1, "CÒI GW: BẬT", 162, 146, 154, 33, &ui_font_vn_12);
    s_bz_gw_lbl = lv_obj_get_child(s_bz_gw_btn, 0);
    lv_obj_add_event_cb(s_bz_gw_btn, node_buzzer_cb, LV_EVENT_CLICKED, (void *)1);

    /* ---- Trang 2/2 (y=28..211): Den & Hen gio bat tat den ---- */
    s_node_p2 = make_panel(s_node_set, 0, 28, 320, 183, 0);
    lv_obj_add_flag(s_node_p2, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_set_hidden(s_node_p2, true);

    s_rly_title = lv_label_create(s_node_p2);
    lv_label_set_text(s_rly_title, "ĐÈN");
    lv_obj_set_pos(s_rly_title, 6, 7);
    lv_obj_set_width(s_rly_title, 102);
    lv_label_set_long_mode(s_rly_title, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(s_rly_title, &ui_font_vn_12, LV_PART_MAIN);

    make_clock_pill(&s_rly_clk, s_node_p2, 112, 4, 94, 19);

    s_rly_st_pill = make_panel(s_node_p2, 212, 3, 104, 22, 5);
    s_rly_st_lbl = lv_label_create(s_rly_st_pill);
    lv_obj_set_style_text_font(s_rly_st_lbl, &ui_font_vn_12, LV_PART_MAIN);
    lv_obj_center(s_rly_st_lbl);

    /* 3 che do: TAT DEN / BAT DEN / HEN GIO */
    const char *mnames[3] = {"TẮT ĐÈN", "BẬT ĐÈN", "HẸN GIỜ"};
    const int32_t mx[3] = {4, 106, 208};
    const int32_t mw[3] = {98, 98, 108};
    const hmi_relay_mode_t mvals[3] = {HMI_RELAY_OFF, HMI_RELAY_ON, HMI_RELAY_AUTO};
    for (uint32_t i = 0; i < 3; ++i) {
        s_rly_mode_btns[i] = make_btn(s_node_p2, mnames[i], mx[i], 30, mw[i], 30, &ui_font_vn_14);
        lv_obj_add_event_cb(s_rly_mode_btns[i], relay_mode_cb, LV_EVENT_CLICKED, (void *)(intptr_t)mvals[i]);
    }

    /* 2 dong chinh gio bat / tat den (buoc tung phut: -1p / +1p, ho tro nhan giu) */
    const char *snames[2] = {"Giờ bật đèn", "Giờ tắt đèn"};
    const intptr_t mcodes[2] = {-1, -2};
    const intptr_t pcodes[2] = { 1,  2};
    for (uint32_t i = 0; i < 2; ++i) {
        const int32_t y = 65 + (int32_t)i * 40;
        s_rly_sched_rows[i] = make_panel(s_node_p2, 4, y, 312, 36, 6);
        lv_obj_add_flag(s_rly_sched_rows[i], LV_OBJ_FLAG_GESTURE_BUBBLE);

        s_rly_sched_names[i] = lv_label_create(s_rly_sched_rows[i]);
        lv_label_set_text(s_rly_sched_names[i], snames[i]);
        lv_obj_set_pos(s_rly_sched_names[i], 8, 9);
        lv_obj_set_width(s_rly_sched_names[i], 128);
        lv_obj_set_style_text_font(s_rly_sched_names[i], &ui_font_vn_14, LV_PART_MAIN);

        s_rly_sched_minus[i] = make_btn(s_rly_sched_rows[i], "-1p", 140, 4, 44, 28, &ui_font_vn_12);
        lv_obj_add_event_cb(s_rly_sched_minus[i], relay_sched_step_cb, LV_EVENT_SHORT_CLICKED, (void *)mcodes[i]);
        lv_obj_add_event_cb(s_rly_sched_minus[i], relay_sched_step_cb, LV_EVENT_LONG_PRESSED_REPEAT, (void *)mcodes[i]);

        s_rly_sched_vals[i] = lv_label_create(s_rly_sched_rows[i]);
        lv_label_set_text(s_rly_sched_vals[i], "18:00");
        lv_obj_set_pos(s_rly_sched_vals[i], 186, 7);
        lv_obj_set_width(s_rly_sched_vals[i], 72);
        lv_obj_set_style_text_align(s_rly_sched_vals[i], LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_text_font(s_rly_sched_vals[i], &lv_font_montserrat_20, LV_PART_MAIN);

        s_rly_sched_plus[i] = make_btn(s_rly_sched_rows[i], "+1p", 260, 4, 44, 28, &ui_font_vn_12);
        lv_obj_add_event_cb(s_rly_sched_plus[i], relay_sched_step_cb, LV_EVENT_SHORT_CLICKED, (void *)pcodes[i]);
        lv_obj_add_event_cb(s_rly_sched_plus[i], relay_sched_step_cb, LV_EVENT_LONG_PRESSED_REPEAT, (void *)pcodes[i]);
    }

    /* Bao ve tu ngat qua tai + Nut mo khoa / gui lai */
    s_rly_cut_btn = make_btn(s_node_p2, "TỰ NGẮT QUÁ TẢI: BẬT", 4, 146, 212, 33, &ui_font_vn_12);
    s_rly_cut_lbl = lv_obj_get_child(s_rly_cut_btn, 0);
    lv_obj_add_event_cb(s_rly_cut_btn, relay_cut_cb, LV_EVENT_CLICKED, NULL);

    s_rly_reset_btn = make_btn(s_node_p2, "GỬI LẠI", 220, 146, 96, 33, &ui_font_vn_12);
    lv_obj_add_event_cb(s_rly_reset_btn, relay_reset_cb, LV_EVENT_CLICKED, NULL);

    /* Thanh chuyen trang co dinh o day (y=211..240) */
    s_node_pager = make_panel(s_node_set, 0, 211, 320, 29, 0);
    s_node_pg_prev_btn = make_btn(s_node_pager, "< NGƯỠNG", 4, 3, 98, 23, &ui_font_vn_12);
    lv_obj_add_event_cb(s_node_pg_prev_btn, node_set_prev_page_cb, LV_EVENT_CLICKED, NULL);

    s_node_pg_lbl = lv_label_create(s_node_pager);
    lv_label_set_text(s_node_pg_lbl, "Trang 1/2");
    lv_obj_set_pos(s_node_pg_lbl, 104, 6);
    lv_obj_set_width(s_node_pg_lbl, 112);
    lv_obj_set_style_text_align(s_node_pg_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_node_pg_lbl, &ui_font_vn_12, LV_PART_MAIN);

    s_node_pg_next_btn = make_btn(s_node_pager, "ĐÈN & GIỜ >", 218, 3, 98, 23, &ui_font_vn_12);
    lv_obj_add_event_cb(s_node_pg_next_btn, node_set_next_page_cb, LV_EVENT_CLICKED, NULL);
}

static void net_set_build(void)
{
    s_net_set = lv_obj_create(NULL);
    style_screen(s_net_set);

    s_net_top = make_panel(s_net_set, 0, 0, 320, 30, 0);
    s_net_back_btn = make_btn(s_net_top, "< BACK", 2, 2, 68, 25, &lv_font_montserrat_14);
    lv_obj_add_event_cb(s_net_back_btn, open_home_cb, LV_EVENT_CLICKED, NULL);

    s_net_title = lv_label_create(s_net_top);
    lv_label_set_text(s_net_title, "CÀI ĐẶT HỆ THỐNG");
    lv_obj_set_pos(s_net_title, 75, 6);
    lv_obj_set_style_text_font(s_net_title, &ui_font_vn_14, LV_PART_MAIN);

    s_net_pill = make_panel(s_net_top, 242, 4, 76, 21, 5);
    s_net_pill_lbl = lv_label_create(s_net_pill);
    lv_obj_set_style_text_font(s_net_pill_lbl, &ui_font_vn_12, LV_PART_MAIN);
    lv_obj_center(s_net_pill_lbl);

    /* Status summary card */
    s_net_info_card = make_panel(s_net_set, 4, 33, 312, 54, 6);
    s_net_info_line1 = lv_label_create(s_net_info_card);
    lv_obj_set_pos(s_net_info_line1, 8, 4);
    lv_obj_set_width(s_net_info_line1, 296);
    lv_label_set_long_mode(s_net_info_line1, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(s_net_info_line1, &ui_font_vn_14, LV_PART_MAIN);
    s_net_info_line2 = lv_label_create(s_net_info_card);
    lv_obj_set_pos(s_net_info_line2, 8, 30);
    lv_obj_set_width(s_net_info_line2, 194);
    lv_label_set_long_mode(s_net_info_line2, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(s_net_info_line2, &ui_font_vn_12, LV_PART_MAIN);

    make_clock_pill(&s_net_clk, s_net_info_card, 206, 26, 98, 21);

    /* Mode selector */
    const char *mode_names[4] = {"WIFI", "4G", "TỰ ĐỘNG", "TẮT"};
    const hmi_net_mode_t modes[4] = {HMI_NET_MODE_WIFI, HMI_NET_MODE_4G,
                                     HMI_NET_MODE_AUTO, HMI_NET_MODE_OFF};
    for (uint32_t i = 0; i < 4; ++i) {
        s_net_mode_btns[i] = make_btn(s_net_set, mode_names[i],
                                      4 + (int32_t)i * 79, 91, 75, 27, &ui_font_vn_14);
        lv_obj_add_event_cb(s_net_mode_btns[i], net_mode_cb, LV_EVENT_CLICKED,
                            (void *)(intptr_t)modes[i]);
    }

    s_net_wifi_btn = make_btn(s_net_set, "NHẬP WIFI", 4, 121, 154, 27, &ui_font_vn_14);
    lv_obj_add_event_cb(s_net_wifi_btn, open_wifi_panel_cb, LV_EVENT_CLICKED, NULL);
    s_net_reconn_btn = make_btn(s_net_set, "KẾT NỐI LẠI", 162, 121, 154, 27, &ui_font_vn_14);
    lv_obj_add_event_cb(s_net_reconn_btn, reconnect_cb, LV_EVENT_CLICKED, NULL);

    s_net_mqtt_btn = make_btn(s_net_set, "MQTT: BẬT", 4, 151, 102, 27, &ui_font_vn_14);
    lv_obj_add_event_cb(s_net_mqtt_btn, mqtt_cb, LV_EVENT_CLICKED, NULL);
    s_net_mute_btn = make_btn(s_net_set, "CÒI: BẬT", 109, 151, 102, 27, &ui_font_vn_14);
    lv_obj_add_event_cb(s_net_mute_btn, mute_cb, LV_EVENT_CLICKED, NULL);
    s_net_demo_btn = make_btn(s_net_set, "DEMO: TẮT", 214, 151, 102, 27, &ui_font_vn_14);
    lv_obj_add_event_cb(s_net_demo_btn, demo_cb, LV_EVENT_CLICKED, NULL);

    /* Brightness slider (10%-100%) & Touch Calibration card */
    s_net_bl_card = make_panel(s_net_set, 4, 182, 312, 54, 6);
    s_net_bl_title = lv_label_create(s_net_bl_card);
    lv_label_set_text(s_net_bl_title, "SÁNG");
    lv_obj_set_pos(s_net_bl_title, 6, 18);
    lv_obj_set_style_text_font(s_net_bl_title, &ui_font_vn_14, LV_PART_MAIN);

    s_net_bl_slider = lv_slider_create(s_net_bl_card);
    lv_slider_set_range(s_net_bl_slider, 10, 100);
    lv_obj_set_pos(s_net_bl_slider, 52, 21);
    lv_obj_set_size(s_net_bl_slider, 96, 12);
    lv_obj_set_ext_click_area(s_net_bl_slider, 10);
    lv_obj_add_event_cb(s_net_bl_slider, brightness_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_net_bl_slider, brightness_release_cb, LV_EVENT_RELEASED, NULL);

    s_net_bl_val_lbl = lv_label_create(s_net_bl_card);
    lv_label_set_text(s_net_bl_val_lbl, "100%");
    lv_obj_set_pos(s_net_bl_val_lbl, 163, 19);
    lv_obj_set_width(s_net_bl_val_lbl, 38);
    lv_obj_set_style_text_align(s_net_bl_val_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_net_bl_val_lbl, &lv_font_montserrat_14, LV_PART_MAIN);

    s_net_cal_btn = make_btn(s_net_bl_card, "CẢM ỨNG", 204, 12, 102, 30, &ui_font_vn_14);
    lv_obj_add_event_cb(s_net_cal_btn, open_touch_cal_cb, LV_EVENT_CLICKED, NULL);

    /* Fullscreen 4-Corner Touch Calibration Overlay on top layer (works over any screen) */
    s_cal_panel = make_panel(lv_layer_top(), 0, 0, 320, 240, 0);
    style_box(s_cal_panel, lv_color_black(), lv_color_black(), 0, 0);
    lv_obj_set_hidden(s_cal_panel, true);

    s_cal_cross_h = make_panel(s_cal_panel, 8, 18, 24, 4, 1);
    style_box(s_cal_cross_h, lv_color_hex(0xFFE033), lv_color_hex(0xFFE033), 0, 1);
    s_cal_cross_v = make_panel(s_cal_panel, 18, 8, 4, 24, 1);
    style_box(s_cal_cross_v, lv_color_hex(0xFFE033), lv_color_hex(0xFFE033), 0, 1);
    s_cal_dot = make_panel(s_cal_panel, 17, 17, 6, 6, 3);
    style_box(s_cal_dot, lv_color_hex(0xFF3355), lv_color_hex(0xFF3355), 0, 3);

    s_cal_msg = lv_label_create(s_cal_panel);
    lv_obj_set_width(s_cal_msg, 260);
    lv_obj_set_pos(s_cal_msg, 30, 86);
    lv_obj_set_style_text_align(s_cal_msg, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_cal_msg, &ui_font_vn_14, LV_PART_MAIN);
    set_txt_c(s_cal_msg, lv_color_white());

    s_cal_sub = lv_label_create(s_cal_panel);
    lv_obj_set_width(s_cal_sub, 260);
    lv_obj_set_pos(s_cal_sub, 30, 140);
    lv_obj_set_style_text_align(s_cal_sub, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_cal_sub, &ui_font_vn_14, LV_PART_MAIN);
    set_txt_c(s_cal_sub, lv_color_hex(0x4DD4FF));

    /* Fullscreen Wi-Fi Touch Keyboard Overlay (compact top + LARGE 152px 3-page keyboard) */
    s_wifi_panel = make_panel(s_net_set, 0, 0, 320, 240, 0);
    lv_obj_set_hidden(s_wifi_panel, true);

    s_wifi_title = lv_label_create(s_wifi_panel);
    lv_label_set_text(s_wifi_title, "WIFI");
    lv_obj_set_pos(s_wifi_title, 4, 4);
    lv_obj_set_style_text_font(s_wifi_title, &ui_font_vn_14, LV_PART_MAIN);

    s_wifi_hint = lv_label_create(s_wifi_panel);
    lv_label_set_text(s_wifi_hint, "Chữ thường");
    lv_obj_set_pos(s_wifi_hint, 42, 6);
    lv_obj_set_width(s_wifi_hint, 122);
    lv_label_set_long_mode(s_wifi_hint, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(s_wifi_hint, &ui_font_vn_12, LV_PART_MAIN);

    s_wifi_save_btn = make_btn(s_wifi_panel, "LƯU & NỐI", 168, 2, 90, 24, &ui_font_vn_14);
    lv_obj_add_event_cb(s_wifi_save_btn, wifi_save_cb, LV_EVENT_CLICKED, NULL);
    s_wifi_cancel_btn = make_btn(s_wifi_panel, "HỦY", 262, 2, 54, 24, &ui_font_vn_14);
    lv_obj_add_event_cb(s_wifi_cancel_btn, close_wifi_panel_cb, LV_EVENT_CLICKED, NULL);

    s_wifi_ssid = lv_textarea_create(s_wifi_panel);
    lv_obj_set_pos(s_wifi_ssid, 4, 29);
    lv_obj_set_size(s_wifi_ssid, 250, 26);
    lv_textarea_set_one_line(s_wifi_ssid, true);
    lv_textarea_set_placeholder_text(s_wifi_ssid, "Tên Wi-Fi (SSID)");
    lv_obj_add_event_cb(s_wifi_ssid, wifi_textarea_focus_cb, LV_EVENT_CLICKED, NULL);

    s_wifi_scan_btn = make_btn(s_wifi_panel, "QUÉT", 258, 29, 58, 26, &ui_font_vn_14);
    lv_obj_add_event_cb(s_wifi_scan_btn, wifi_scan_cb, LV_EVENT_CLICKED, NULL);

    s_wifi_password = lv_textarea_create(s_wifi_panel);
    lv_obj_set_pos(s_wifi_password, 4, 58);
    lv_obj_set_size(s_wifi_password, 250, 26);
    lv_textarea_set_one_line(s_wifi_password, true);
    lv_textarea_set_password_mode(s_wifi_password, false);
    lv_textarea_set_placeholder_text(s_wifi_password, "Mật khẩu Wi-Fi");
    lv_obj_add_event_cb(s_wifi_password, wifi_textarea_focus_cb, LV_EVENT_CLICKED, NULL);

    s_wifi_eye_btn = make_btn(s_wifi_panel, "ẨN", 258, 58, 58, 26, &ui_font_vn_14);
    s_wifi_eye_lbl = lv_obj_get_child(s_wifi_eye_btn, 0);
    lv_obj_add_event_cb(s_wifi_eye_btn, wifi_eye_cb, LV_EVENT_CLICKED, NULL);

    s_wifi_keyboard = lv_buttonmatrix_create(s_wifi_panel);
    lv_obj_set_pos(s_wifi_keyboard, 0, 87);
    lv_obj_set_size(s_wifi_keyboard, 320, 153);
    lv_buttonmatrix_set_map(s_wifi_keyboard, s_kb_map_lower);
    lv_buttonmatrix_set_ctrl_map(s_wifi_keyboard, s_kb_ctrl_alpha);
    lv_obj_add_event_cb(s_wifi_keyboard, wifi_kb_event_cb, LV_EVENT_VALUE_CHANGED, NULL);

    /* Wi-Fi Scan Results Picker Popup */
    s_scan_panel = make_panel(s_wifi_panel, 6, 28, 308, 208, 6);
    lv_obj_set_hidden(s_scan_panel, true);

    s_scan_title = lv_label_create(s_scan_panel);
    lv_label_set_text(s_scan_title, "CHỌN MẠNG WI-FI");
    lv_obj_set_pos(s_scan_title, 8, 6);
    lv_obj_set_style_text_font(s_scan_title, &ui_font_vn_14, LV_PART_MAIN);

    s_scan_close_btn = make_btn(s_scan_panel, "ĐÓNG", 242, 3, 60, 24, &ui_font_vn_12);
    lv_obj_add_event_cb(s_scan_close_btn, wifi_scan_close_cb, LV_EVENT_CLICKED, NULL);

    s_scan_empty_lbl = lv_label_create(s_scan_panel);
    lv_obj_set_pos(s_scan_empty_lbl, 14, 74);
    lv_obj_set_width(s_scan_empty_lbl, 280);
    lv_obj_set_style_text_align(s_scan_empty_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_scan_empty_lbl, &ui_font_vn_14, LV_PART_MAIN);

    for (uint32_t i = 0; i < HMI_WIFI_SCAN_MAX; ++i) {
        s_scan_btns[i] = make_btn(s_scan_panel, "--", 6, 32 + (int32_t)i * 34, 296, 30, &ui_font_vn_14);
        lv_obj_set_hidden(s_scan_btns[i], true);
        lv_obj_add_event_cb(s_scan_btns[i], wifi_pick_ap_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
}

static void gw_info_build(void)
{
    s_gw_info = lv_obj_create(NULL);
    style_screen(s_gw_info);

    s_gw_top = make_panel(s_gw_info, 0, 0, 320, 30, 0);
    s_gw_back_btn = make_btn(s_gw_top, "< BACK", 2, 2, 64, 25, &lv_font_montserrat_14);
    lv_obj_add_event_cb(s_gw_back_btn, open_home_cb, LV_EVENT_CLICKED, NULL);

    s_gw_title = lv_label_create(s_gw_top);
    lv_label_set_text(s_gw_title, "GATEWAY");
    lv_obj_set_pos(s_gw_title, 72, 6);
    lv_obj_set_style_text_font(s_gw_title, &ui_font_vn_14, LV_PART_MAIN);

    s_gw_st_pill = make_panel(s_gw_top, 158, 4, 86, 21, 5);
    s_gw_st_lbl = lv_label_create(s_gw_st_pill);
    lv_obj_set_style_text_font(s_gw_st_lbl, &ui_font_vn_12, LV_PART_MAIN);
    lv_obj_center(s_gw_st_lbl);

    s_gw_set_btn = make_btn(s_gw_top, "SETTING", 248, 2, 70, 25, &lv_font_montserrat_14);
    lv_obj_add_event_cb(s_gw_set_btn, open_gw_set_cb, LV_EVENT_CLICKED, NULL);

    const char *captions[6] = {"NHIỆT ĐỘ GW", "ĐỘ ẨM GW", "WI-FI",
                               "MẠNG 4G", "MQTT / IP", "NODE LORA"};
    for (uint32_t i = 0; i < 6; ++i) {
        const int32_t x = 4 + (int32_t)(i % 2U) * 158;
        const int32_t y = 34 + (int32_t)(i / 2U) * 53;
        s_gw_cards[i] = make_panel(s_gw_info, x, y, 154, 49, 6);
        s_gw_acc_bars[i] = make_panel(s_gw_cards[i], 2, 4, 4, 41, 2);

        s_gw_caps[i] = lv_label_create(s_gw_cards[i]);
        lv_label_set_text(s_gw_caps[i], captions[i]);
        lv_obj_set_pos(s_gw_caps[i], 8, 1);
        lv_obj_set_style_text_font(s_gw_caps[i], &ui_font_vn_12, LV_PART_MAIN);

        s_gw_lims[i] = lv_label_create(s_gw_cards[i]);
        lv_obj_set_pos(s_gw_lims[i], 90, 2);
        lv_obj_set_width(s_gw_lims[i], 58);
        lv_label_set_long_mode(s_gw_lims[i], LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_align(s_gw_lims[i], LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
        lv_obj_set_style_text_font(s_gw_lims[i], &ui_font_vn_12, LV_PART_MAIN);

        s_gw_values[i] = lv_label_create(s_gw_cards[i]);
        lv_obj_set_width(s_gw_values[i], 138);
        lv_label_set_long_mode(s_gw_values[i], LV_LABEL_LONG_CLIP);
        if (i < 2U) {
            lv_obj_set_pos(s_gw_values[i], 10, 17);
            lv_obj_set_style_text_font(s_gw_values[i], &lv_font_montserrat_20, LV_PART_MAIN);
            s_gw_tracks[i] = make_panel(s_gw_cards[i], 10, 41, 134, 5, 2);
            s_gw_fills[i] = make_panel(s_gw_tracks[i], 0, 0, 0, 5, 2);
        } else {
            lv_obj_set_pos(s_gw_values[i], 10, 22);
            lv_obj_set_style_text_font(s_gw_values[i], (i == 4U) ? &lv_font_montserrat_14 : &ui_font_vn_14, LV_PART_MAIN);
        }
    }

    s_gw_diag = lv_label_create(s_gw_info);
    lv_obj_set_pos(s_gw_diag, 6, 193);
    lv_obj_set_width(s_gw_diag, 210);
    lv_label_set_long_mode(s_gw_diag, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(s_gw_diag, &ui_font_vn_12, LV_PART_MAIN);

    make_clock_pill(&s_gw_clk, s_gw_info, 220, 190, 96, 19);

    s_gw_alert_box = make_panel(s_gw_info, 4, 211, 312, 26, 6);
    s_gw_alert_lbl = lv_label_create(s_gw_alert_box);
    lv_obj_set_style_text_font(s_gw_alert_lbl, &ui_font_vn_12, LV_PART_MAIN);
    lv_obj_center(s_gw_alert_lbl);
}

static void gw_set_build(void)
{
    s_gw_set = lv_obj_create(NULL);
    style_screen(s_gw_set);

    s_gw_set_top = make_panel(s_gw_set, 0, 0, 320, 30, 0);
    s_gw_set_back_btn = make_btn(s_gw_set_top, "< BACK", 2, 2, 64, 25, &lv_font_montserrat_14);
    lv_obj_add_event_cb(s_gw_set_back_btn, open_gw_info_back_cb, LV_EVENT_CLICKED, NULL);

    s_gw_set_title = lv_label_create(s_gw_set_top);
    lv_label_set_text(s_gw_set_title, "NGƯỠNG GATEWAY");
    lv_obj_set_pos(s_gw_set_title, 70, 6);
    lv_obj_set_style_text_font(s_gw_set_title, &ui_font_vn_14, LV_PART_MAIN);

    s_gw_set_rst_btn = make_btn(s_gw_set_top, "RST", 218, 2, 44, 25, &lv_font_montserrat_14);
    lv_obj_add_event_cb(s_gw_set_rst_btn, gw_set_rst_cb, LV_EVENT_CLICKED, NULL);

    s_gw_set_save_btn = make_btn(s_gw_set_top, "LƯU", 265, 2, 53, 25, &ui_font_vn_12);
    lv_obj_add_event_cb(s_gw_set_save_btn, gw_set_save_cb, LV_EVENT_CLICKED, NULL);

    const char *names[3] = {"Chu kỳ đọc DHT GW", "Ngưỡng nhiệt độ GW", "Ngưỡng độ ẩm GW"};
    const intptr_t minus_codes[3] = {-1, -2, -3};
    const intptr_t plus_codes[3]  = { 1,  2,  3};
    const uint8_t en_masks[2] = {HMI_MASK_TEMP, HMI_MASK_HUM};

    for (uint32_t i = 0; i < 3; ++i) {
        const int32_t y = 36 + (int32_t)i * 50;
        s_gw_set_rows[i] = make_panel(s_gw_set, 4, y, 312, 44, 6);

        s_gw_set_names[i] = lv_label_create(s_gw_set_rows[i]);
        lv_label_set_text(s_gw_set_names[i], names[i]);
        lv_obj_set_pos(s_gw_set_names[i], 8, 4);
        lv_obj_set_width(s_gw_set_names[i], 148);
        lv_label_set_long_mode(s_gw_set_names[i], LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_font(s_gw_set_names[i], &ui_font_vn_12, LV_PART_MAIN);

        s_gw_set_vals[i] = lv_label_create(s_gw_set_rows[i]);
        lv_obj_set_pos(s_gw_set_vals[i], 8, 20);
        lv_obj_set_width(s_gw_set_vals[i], 120);
        lv_obj_set_style_text_font(s_gw_set_vals[i], &lv_font_montserrat_16, LV_PART_MAIN);

        s_gw_set_minus[i] = make_btn(s_gw_set_rows[i], "-", 174, 7, 36, 30, &lv_font_montserrat_16);
        lv_obj_add_event_cb(s_gw_set_minus[i], gw_set_step_cb, LV_EVENT_CLICKED, (void *)minus_codes[i]);

        s_gw_set_plus[i] = make_btn(s_gw_set_rows[i], "+", 216, 7, 36, 30, &lv_font_montserrat_16);
        lv_obj_add_event_cb(s_gw_set_plus[i], gw_set_step_cb, LV_EVENT_CLICKED, (void *)plus_codes[i]);

        if (i > 0U) {
            s_gw_set_en[i - 1U] = make_btn(s_gw_set_rows[i], "BẬT", 258, 7, 48, 30, &ui_font_vn_12);
            s_gw_set_en_lbl[i - 1U] = lv_obj_get_child(s_gw_set_en[i - 1U], 0);
            lv_obj_add_event_cb(s_gw_set_en[i - 1U], gw_set_en_cb, LV_EVENT_CLICKED,
                                (void *)(intptr_t)en_masks[i - 1U]);
        }
    }

    s_gw_set_bz_btn = make_btn(s_gw_set, "CÒI GW: BẬT", 4, 190, 154, 42, &ui_font_vn_14);
    s_gw_set_bz_lbl = lv_obj_get_child(s_gw_set_bz_btn, 0);
    lv_obj_add_event_cb(s_gw_set_bz_btn, gw_set_bz_cb, LV_EVENT_CLICKED, NULL);

    s_gw_set_note_box = make_panel(s_gw_set, 162, 190, 154, 42, 6);
    s_gw_set_note_lbl = lv_label_create(s_gw_set_note_box);
    lv_obj_set_style_text_font(s_gw_set_note_lbl, &ui_font_vn_12, LV_PART_MAIN);
    lv_obj_center(s_gw_set_note_lbl);
}

static void alarm_log_build(void)
{
    s_alarm_log = lv_obj_create(NULL);
    style_screen(s_alarm_log);

    /* Topbar (0..28) */
    s_log_top = make_panel(s_alarm_log, 0, 0, 320, 28, 0);
    s_log_back_btn = make_btn(s_log_top, "< BACK", 2, 2, 58, 23, &lv_font_montserrat_14);
    lv_obj_add_event_cb(s_log_back_btn, alarm_log_back_cb, LV_EVENT_CLICKED, NULL);

    s_log_title = lv_label_create(s_log_top);
    lv_label_set_text(s_log_title, "CẢNH BÁO (0/50)");
    lv_obj_set_pos(s_log_title, 64, 5);
    lv_obj_set_style_text_font(s_log_title, &ui_font_vn_14, LV_PART_MAIN);

    s_log_gw_temp = lv_label_create(s_log_top);
    lv_label_set_text(s_log_gw_temp, "GW --\xC2\xB0""C");
    lv_obj_set_pos(s_log_gw_temp, 184, 7);
    lv_obj_set_width(s_log_gw_temp, 74);
    lv_obj_set_style_text_align(s_log_gw_temp, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_log_gw_temp, &ui_font_vn_12, LV_PART_MAIN);

    s_log_clear_btn = make_btn(s_log_top, "XÓA", 264, 2, 52, 23, &ui_font_vn_12);
    lv_obj_add_event_cb(s_log_clear_btn, alarm_log_clear_cb, LV_EVENT_CLICKED, NULL);

    /* Ben trai (x=2..226, y=30..238): Bang ke o luoi SCADA (5 dong/trang x 10 trang = 50 muc) */
    s_log_tbl_box = make_panel(s_alarm_log, 2, 30, 224, 208, 3);
    lv_obj_add_flag(s_log_tbl_box, LV_OBJ_FLAG_GESTURE_BUBBLE);

    s_log_hdr = make_panel(s_log_tbl_box, 1, 1, 222, 20, 0);
    const char *hdr_txt[2] = {"NG", "SỰ CỐ & THỜI GIAN"};
    const int32_t hdr_x[2] = {0, 36};
    const int32_t hdr_w[2] = {34, 185};
    for (uint32_t i = 0; i < 2; ++i) {
        s_log_hdr_lbls[i] = lv_label_create(s_log_hdr);
        lv_label_set_text(s_log_hdr_lbls[i], hdr_txt[i]);
        lv_obj_set_pos(s_log_hdr_lbls[i], hdr_x[i], 2);
        lv_obj_set_width(s_log_hdr_lbls[i], hdr_w[i]);
        lv_obj_set_style_text_align(s_log_hdr_lbls[i], LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_text_font(s_log_hdr_lbls[i], &ui_font_vn_12, LV_PART_MAIN);
    }
    s_log_hdr_div = make_panel(s_log_hdr, 34, 0, 1, 20, 0);

    /* Vung 5 dong co dinh (5 x 32 = 160 px): khong tao 50 widget, ho tro vuot lat trang */
    s_log_list = lv_obj_create(s_log_tbl_box);
    lv_obj_set_pos(s_log_list, 1, 21);
    lv_obj_set_size(s_log_list, 222, 160);
    lv_obj_set_style_pad_all(s_log_list, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_log_list, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_log_list, 0, LV_PART_MAIN);
    lv_obj_remove_flag(s_log_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_log_list, LV_OBJ_FLAG_GESTURE_BUBBLE);

    s_log_empty_lbl = lv_label_create(s_log_list);
    lv_label_set_text(s_log_empty_lbl, "Chưa có cảnh báo\n(Lưu tối đa 50 sự cố - Vuốt / Bấm trang)");
    lv_obj_set_width(s_log_empty_lbl, 210);
    lv_obj_set_style_text_align(s_log_empty_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_log_empty_lbl, &ui_font_vn_12, LV_PART_MAIN);
    lv_obj_align(s_log_empty_lbl, LV_ALIGN_CENTER, 0, 0);

    for (uint32_t i = 0; i < UI_LOG_PAGE_ROWS; ++i) {
        lv_obj_t *row = make_panel(s_log_list, 0, (int32_t)i * 32, 222, 32, 0);
        lv_obj_add_flag(row, LV_OBJ_FLAG_GESTURE_BUBBLE);
        lv_obj_set_hidden(row, true);
        s_log_rows[i] = row;

        s_log_bars[i] = make_panel(row, 0, 1, 3, 29, 0);
        s_log_vdiv[i] = make_panel(row, 34, 0, 1, 32, 0);

        s_log_src_lbls[i] = lv_label_create(row);
        lv_obj_set_pos(s_log_src_lbls[i], 3, 9);
        lv_obj_set_width(s_log_src_lbls[i], 31);
        lv_obj_set_style_text_align(s_log_src_lbls[i], LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_text_font(s_log_src_lbls[i], &ui_font_vn_12, LV_PART_MAIN);

        s_log_msg_lbls[i] = lv_label_create(row);
        lv_obj_set_pos(s_log_msg_lbls[i], 38, 1);
        lv_obj_set_width(s_log_msg_lbls[i], 181);
        lv_label_set_long_mode(s_log_msg_lbls[i], LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_font(s_log_msg_lbls[i], &ui_font_vn_12, LV_PART_MAIN);

        s_log_ts_lbls[i] = lv_label_create(row);
        lv_obj_set_pos(s_log_ts_lbls[i], 38, 16);
        lv_obj_set_width(s_log_ts_lbls[i], 181);
        lv_label_set_long_mode(s_log_ts_lbls[i], LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_font(s_log_ts_lbls[i], &ui_font_vn_12, LV_PART_MAIN);
    }

    /* Thanh phan trang day bang (y=181..207, h=26 px): [ < TRUOC ]  Tr 1/1  [ SAU > ] */
    s_log_pager = make_panel(s_log_tbl_box, 1, 181, 222, 26, 0);
    s_log_prev_btn = make_btn(s_log_pager, "< TRƯỚC", 4, 2, 68, 22, &ui_font_vn_12);
    lv_obj_add_event_cb(s_log_prev_btn, alarm_log_prev_cb, LV_EVENT_CLICKED, NULL);

    s_log_page_lbl = lv_label_create(s_log_pager);
    lv_label_set_text(s_log_page_lbl, "Tr 1/1");
    lv_obj_set_pos(s_log_page_lbl, 74, 5);
    lv_obj_set_width(s_log_page_lbl, 74);
    lv_obj_set_style_text_align(s_log_page_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_log_page_lbl, &ui_font_vn_12, LV_PART_MAIN);

    s_log_next_btn = make_btn(s_log_pager, "SAU >", 150, 2, 68, 22, &ui_font_vn_12);
    lv_obj_add_event_cb(s_log_next_btn, alarm_log_next_cb, LV_EVENT_CLICKED, NULL);

    /* Ho tro vuot len/xuong hoac trai/phai tren man hinh canh bao de lat trang */
    lv_obj_add_event_cb(s_alarm_log, alarm_log_gesture_cb, LV_EVENT_GESTURE, NULL);

    /* Ben phai (x=228..318, y=30..238): Cot Status 3 o kieu M.CT09 */
    const char *stat_caps[3] = {"MỨC ĐỘ", "SỐ SỰ CỐ", "TRẠNG THÁI"};
    const int32_t stat_y[3] = {30, 101, 170};
    const int32_t stat_h[3] = {68, 66, 68};
    for (uint32_t i = 0; i < 3; ++i) {
        s_log_stat_cards[i] = make_panel(s_alarm_log, 228, stat_y[i], 90, stat_h[i], 4);
        s_log_stat_caps[i] = lv_label_create(s_log_stat_cards[i]);
        lv_label_set_text(s_log_stat_caps[i], stat_caps[i]);
        lv_obj_set_pos(s_log_stat_caps[i], 2, 4);
        lv_obj_set_width(s_log_stat_caps[i], 86);
        lv_obj_set_style_text_align(s_log_stat_caps[i], LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_text_font(s_log_stat_caps[i], &ui_font_vn_12, LV_PART_MAIN);
    }

    /* O 1: MUC DO + 5 vach tin hieu */
    s_log_qual_val = lv_label_create(s_log_stat_cards[0]);
    lv_label_set_text(s_log_qual_val, "GOOD");
    lv_obj_set_pos(s_log_qual_val, 2, 22);
    lv_obj_set_width(s_log_qual_val, 86);
    lv_obj_set_style_text_align(s_log_qual_val, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_log_qual_val, &ui_font_vn_14, LV_PART_MAIN);
    for (uint32_t s = 0; s < 5; ++s) {
        s_log_q_segs[s] = make_panel(s_log_stat_cards[0], 11 + (int32_t)s * 14, 48, 11, 6, 1);
    }

    /* O 2: SO SU CO (khung trang tuong phan cao giong Current setting) */
    s_log_cnt_box = make_panel(s_log_stat_cards[1], 10, 25, 70, 30, 4);
    s_log_cnt_val = lv_label_create(s_log_cnt_box);
    lv_label_set_text(s_log_cnt_val, "00");
    lv_obj_set_style_text_font(s_log_cnt_val, &lv_font_montserrat_20, LV_PART_MAIN);
    lv_obj_center(s_log_cnt_val);

    /* O 3: TRANG THAI (RUNNING / ALARM! / LOST GW) */
    s_log_state_val = lv_label_create(s_log_stat_cards[2]);
    lv_label_set_text(s_log_state_val, "RUNNING");
    lv_obj_set_pos(s_log_state_val, 2, 30);
    lv_obj_set_width(s_log_state_val, 86);
    lv_obj_set_style_text_align(s_log_state_val, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_log_state_val, &lv_font_montserrat_16, LV_PART_MAIN);
}

static void energy_build(void)
{
    s_energy = lv_obj_create(NULL);
    style_screen(s_energy);

    /* Topbar (0..28) */
    s_eng_top = make_panel(s_energy, 0, 0, 320, 28, 0);
    s_eng_back_btn = make_btn(s_eng_top, "< BACK", 2, 2, 58, 23, &lv_font_montserrat_14);
    lv_obj_add_event_cb(s_eng_back_btn, open_home_cb, LV_EVENT_CLICKED, NULL);

    s_eng_title = lv_label_create(s_eng_top);
    lv_label_set_text(s_eng_title, "SẢN LƯỢNG kWh (7 NGÀY)");
    lv_obj_set_pos(s_eng_title, 62, 5);
    lv_obj_set_width(s_eng_title, 192);
    lv_obj_set_style_text_align(s_eng_title, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_eng_title, &ui_font_vn_14, LV_PART_MAIN);

    s_eng_src_btn = make_btn(s_eng_top, "TỔNG", 256, 2, 60, 23, &ui_font_vn_12);
    lv_obj_add_event_cb(s_eng_src_btn, energy_src_cycle_cb, LV_EVENT_CLICKED, NULL);

    /* Ben trai (x=2..226, y=30..238): Bieu do 7 cot kWh theo ngay */
    s_eng_chart_box = make_panel(s_energy, 2, 30, 224, 208, 4);

    s_eng_sub_lbl = lv_label_create(s_eng_chart_box);
    lv_label_set_text(s_eng_sub_lbl, "kWh/ngày - Tổng 4 Node");
    lv_obj_set_pos(s_eng_sub_lbl, 6, 4);
    lv_obj_set_width(s_eng_sub_lbl, 212);
    lv_obj_set_style_text_font(s_eng_sub_lbl, &ui_font_vn_12, LV_PART_MAIN);

    /* 3 duong luoi ngang + nhan truc Y (max, mid, 0.0) */
    const int32_t gy[3] = {38, 104, 170};
    for (uint32_t i = 0; i < 3; ++i) {
        s_eng_grid[i] = make_panel(s_eng_chart_box, 32, gy[i], 186, 1, 0);
        s_eng_ytick[i] = lv_label_create(s_eng_chart_box);
        lv_label_set_text(s_eng_ytick[i], (i == 2U) ? "0.0" : (i == 1U ? "0.5" : "1.0"));
        lv_obj_set_pos(s_eng_ytick[i], 2, gy[i] - 7);
        lv_obj_set_width(s_eng_ytick[i], 28);
        lv_obj_set_style_text_align(s_eng_ytick[i], LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
        lv_obj_set_style_text_font(s_eng_ytick[i], &ui_font_vn_12, LV_PART_MAIN);
    }

    for (uint32_t d = 0; d < HMI_ENERGY_DAYS; ++d) {
        const int32_t bx = 38 + (int32_t)d * 26;
        s_eng_bars[d] = make_panel(s_eng_chart_box, bx, 167, 16, 3, 2);

        s_eng_bar_vals[d] = lv_label_create(s_eng_chart_box);
        lv_label_set_text(s_eng_bar_vals[d], "");
        lv_obj_set_pos(s_eng_bar_vals[d], bx - 6, 152);
        lv_obj_set_width(s_eng_bar_vals[d], 28);
        lv_obj_set_style_text_align(s_eng_bar_vals[d], LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_text_font(s_eng_bar_vals[d], &ui_font_vn_12, LV_PART_MAIN);

        s_eng_bar_days[d] = lv_label_create(s_eng_chart_box);
        lv_label_set_text(s_eng_bar_days[d], "--");
        lv_obj_set_pos(s_eng_bar_days[d], bx - 5, 173);
        lv_obj_set_width(s_eng_bar_days[d], 26);
        lv_obj_set_style_text_align(s_eng_bar_days[d], LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_text_font(s_eng_bar_days[d], &ui_font_vn_12, LV_PART_MAIN);
    }

    s_eng_foot_lbl = lv_label_create(s_eng_chart_box);
    lv_label_set_text(s_eng_foot_lbl, "Tự lưu NVS - Chờ giờ");
    lv_obj_set_pos(s_eng_foot_lbl, 6, 190);
    lv_obj_set_width(s_eng_foot_lbl, 212);
    lv_obj_set_style_text_align(s_eng_foot_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_eng_foot_lbl, &ui_font_vn_12, LV_PART_MAIN);

    /* Ben phai (x=228..318, y=30..238): 3 o thong ke kieu M.CT09 */
    const char *caps[3] = {"HÔM NAY", "TỔNG 7 NGÀY", "TÍCH LŨY"};
    const int32_t sy[3] = {30, 101, 170};
    const int32_t sh[3] = {68, 66, 68};
    for (uint32_t i = 0; i < 3; ++i) {
        s_eng_stat_cards[i] = make_panel(s_energy, 228, sy[i], 90, sh[i], 4);

        s_eng_stat_caps[i] = lv_label_create(s_eng_stat_cards[i]);
        lv_label_set_text(s_eng_stat_caps[i], caps[i]);
        lv_obj_set_pos(s_eng_stat_caps[i], 2, 4);
        lv_obj_set_width(s_eng_stat_caps[i], 86);
        lv_obj_set_style_text_align(s_eng_stat_caps[i], LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_text_font(s_eng_stat_caps[i], &ui_font_vn_12, LV_PART_MAIN);

        s_eng_stat_vals[i] = lv_label_create(s_eng_stat_cards[i]);
        lv_label_set_text(s_eng_stat_vals[i], "0.00");
        lv_obj_set_pos(s_eng_stat_vals[i], 2, 22);
        lv_obj_set_width(s_eng_stat_vals[i], 86);
        lv_obj_set_style_text_align(s_eng_stat_vals[i], LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_text_font(s_eng_stat_vals[i], &lv_font_montserrat_20, LV_PART_MAIN);

        s_eng_stat_subs[i] = lv_label_create(s_eng_stat_cards[i]);
        lv_label_set_text(s_eng_stat_subs[i], "kWh");
        lv_obj_set_pos(s_eng_stat_subs[i], 2, 47);
        lv_obj_set_width(s_eng_stat_subs[i], 86);
        lv_obj_set_style_text_align(s_eng_stat_subs[i], LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_text_font(s_eng_stat_subs[i], &ui_font_vn_12, LV_PART_MAIN);
    }
}

static void build_ui(void)
{
    build_home();
    detail_build();
    node_set_build();
    net_set_build();
    gw_info_build();
    gw_set_build();
    alarm_log_build();
    energy_build();
    apply_theme(true);
    home_refresh();
    detail_refresh();
    node_set_refresh();
    net_set_refresh();
    gw_info_refresh();
    gw_set_refresh();
    alarm_log_refresh();
    energy_refresh();
    lv_timer_create(ui_refresh_cb, 150, NULL);
}

void ui_hmi_init(lv_display_t *disp)
{
    (void)disp;
    hmi_model_t model;
    hmi_model_get_snapshot(&model);
    bsp_lcd_set_brightness(model.brightness_pct);
    build_ui();
    lv_screen_load(s_home);
    if (!bsp_touch_is_calibrated()) {
        start_touch_cal(false);
    }
}
