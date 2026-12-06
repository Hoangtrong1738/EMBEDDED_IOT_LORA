#pragma once

#include <stdbool.h>
#include <stdint.h>

#define GW_LIMIT_MASK_VOLT  (1U << 0)
#define GW_LIMIT_MASK_AMP   (1U << 1)
#define GW_LIMIT_MASK_WATT  (1U << 2)
#define GW_LIMIT_MASK_TEMP  (1U << 3)
#define GW_LIMIT_MASK_HUM   (1U << 4)
#define GW_LIMIT_MASK_ALL   0x1FU

/* Bitmask xac dinh truong nao co mat trong ban tin JSON MQTT (ho tro partial JSON) */
#define GW_PATCH_PERIOD       (1U << 0)
#define GW_PATCH_VOLT         (1U << 1)
#define GW_PATCH_AMP          (1U << 2)
#define GW_PATCH_WATT         (1U << 3)
#define GW_PATCH_TEMP         (1U << 4)
#define GW_PATCH_HUM          (1U << 5)
#define GW_PATCH_VOLT_EN      (1U << 6)
#define GW_PATCH_AMP_EN       (1U << 7)
#define GW_PATCH_WATT_EN      (1U << 8)
#define GW_PATCH_TEMP_EN      (1U << 9)
#define GW_PATCH_HUM_EN       (1U << 10)
#define GW_PATCH_BUZZER       (1U << 11)
#define GW_PATCH_BUZZER_NODE  (1U << 12)

typedef struct {
    uint16_t period_s;     /* 1..3600 s, mac dinh 10 s */
    uint16_t volt_max;     /* 200..300 V, mac dinh 250 V */
    uint16_t amp_max_x10;  /* 5..300 (0.5..30.0 A), mac dinh 100 (10.0 A) */
    uint16_t watt_max;     /* 100..6000 W, mac dinh 2000 W */
    uint16_t temp_max;     /* 20..100 C, mac dinh 60 C */
    uint16_t hum_max;      /* 30..100 %, mac dinh 90 % */
    uint8_t  en_mask;      /* bit0..4 bat/tat tung nguong, mac dinh 0x1F */
    uint8_t  buzzer_node;  /* 0/1 coi tai Node STM32, mac dinh 1 */
    uint8_t  buzzer;       /* 0/1 coi tai Gateway, mac dinh 1 */
} gw_limits_t;

typedef struct {
    uint16_t    field_mask;
    gw_limits_t values;
} gw_limits_patch_t;

typedef enum {
    LIM_PERIOD = 0,
    LIM_VOLT,
    LIM_AMP,
    LIM_WATT,
    LIM_TEMP,
    LIM_HUM,
    LIM_EN_MASK,
    LIM_BUZZER_NODE,
    LIM_BUZZER,
    LIM_COUNT
} gw_limit_id_t;

typedef enum {
    GW_RELAY_OFF  = 0,     /* Tat thu cong */
    GW_RELAY_ON   = 1,     /* Bat thu cong */
    GW_RELAY_AUTO = 2,     /* Tu dong bat/tat theo lich RTC noi (tiet kiem dien) */
} gw_relay_mode_t;

typedef struct {
    uint8_t  mode;         /* gw_relay_mode_t: 0=OFF, 1=ON, 2=AUTO */
    uint8_t  auto_cut;     /* 1=Tu ngat Relay bao ve khi qua tai/qua ap/qua nhiet */
    uint16_t on_min;       /* Phut bat trong ngay (0..1439), vd 18:00 = 1080 */
    uint16_t off_min;      /* Phut tat trong ngay (0..1439), vd 05:30 = 330, 23:00 = 1380 */
} gw_relay_cfg_t;

typedef struct {
    bool           has_mode;
    bool           has_auto_cut;
    bool           has_on_min;
    bool           has_off_min;
    gw_relay_cfg_t cfg;
} gw_relay_patch_t;

void gw_relay_defaults(uint8_t node_id, gw_relay_cfg_t *cfg);
void gw_relay_clamp(gw_relay_cfg_t *cfg);
void gw_relay_apply_patch(gw_relay_cfg_t *dst, const gw_relay_patch_t *patch);
bool gw_relay_eval_schedule(const gw_relay_cfg_t *cfg, uint16_t now_min);

void gw_limits_defaults(gw_limits_t *limits);
void gw_limits_clamp(gw_limits_t *limits);
void gw_limits_apply_patch(gw_limits_t *dst, const gw_limits_patch_t *patch);
bool gw_limits_equal(const gw_limits_t *left, const gw_limits_t *right);
int gw_limit_get(const gw_limits_t *limits, gw_limit_id_t id);
void gw_limit_set(gw_limits_t *limits, gw_limit_id_t id, int value);
int gw_limit_step(gw_limit_id_t id, int value, int direction);
