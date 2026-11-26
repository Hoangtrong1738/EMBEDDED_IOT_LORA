#include "gw_limits.h"
#include <stddef.h>

static const int min_values[LIM_COUNT]  = {    1, 200,   5,  100,  20,  30,    0, 0, 0 };
static const int max_values[LIM_COUNT]  = { 3600, 300, 300, 6000, 100, 100, 0x1F, 1, 1 };
static const int step_values[LIM_COUNT] = {    5,   5,   5,   50,   1,   5,    1, 1, 1 };

static int clamp_val(gw_limit_id_t id, int value)
{
    if (id >= LIM_COUNT) return value;
    if (value < min_values[id]) return min_values[id];
    if (value > max_values[id]) return max_values[id];
    return value;
}

void gw_limits_defaults(gw_limits_t *limits)
{
    if (limits == NULL) return;
    limits->period_s    = 10U;
    limits->volt_max    = 250U;
    limits->amp_max_x10 = 100U;
    limits->watt_max    = 2000U;
    limits->temp_max    = 60U;
    limits->hum_max     = 90U;
    limits->en_mask     = GW_LIMIT_MASK_ALL;
    limits->buzzer_node = 1U;
    limits->buzzer      = 1U;
}

int gw_limit_get(const gw_limits_t *limits, gw_limit_id_t id)
{
    if (limits == NULL) return 0;
    switch (id) {
    case LIM_PERIOD:      return limits->period_s;
    case LIM_VOLT:        return limits->volt_max;
    case LIM_AMP:         return limits->amp_max_x10;
    case LIM_WATT:        return limits->watt_max;
    case LIM_TEMP:        return limits->temp_max;
    case LIM_HUM:         return limits->hum_max;
    case LIM_EN_MASK:     return limits->en_mask;
    case LIM_BUZZER_NODE: return limits->buzzer_node;
    case LIM_BUZZER:      return limits->buzzer;
    default:              return 0;
    }
}

void gw_limit_set(gw_limits_t *limits, gw_limit_id_t id, int value)
{
    if (limits == NULL) return;
    value = clamp_val(id, value);
    switch (id) {
    case LIM_PERIOD:      limits->period_s    = (uint16_t)value; break;
    case LIM_VOLT:        limits->volt_max    = (uint16_t)value; break;
    case LIM_AMP:         limits->amp_max_x10 = (uint16_t)value; break;
    case LIM_WATT:        limits->watt_max    = (uint16_t)value; break;
    case LIM_TEMP:        limits->temp_max    = (uint16_t)value; break;
    case LIM_HUM:         limits->hum_max     = (uint16_t)value; break;
    case LIM_EN_MASK:     limits->en_mask     = (uint8_t)((unsigned)value & GW_LIMIT_MASK_ALL); break;
    case LIM_BUZZER_NODE: limits->buzzer_node = (uint8_t)(value ? 1U : 0U); break;
    case LIM_BUZZER:      limits->buzzer      = (uint8_t)(value ? 1U : 0U); break;
    default: break;
    }
}

void gw_limits_clamp(gw_limits_t *limits)
{
    if (limits == NULL) return;
    for (int id = 0; id < LIM_COUNT; ++id) {
        gw_limit_set(limits, (gw_limit_id_t)id, gw_limit_get(limits, (gw_limit_id_t)id));
    }
}

void gw_limits_apply_patch(gw_limits_t *dst, const gw_limits_patch_t *patch)
{
    if (dst == NULL || patch == NULL || patch->field_mask == 0U) return;
    const uint16_t m = patch->field_mask;
    const gw_limits_t *v = &patch->values;

    if (m & GW_PATCH_PERIOD)      dst->period_s    = v->period_s;
    if (m & GW_PATCH_VOLT)        dst->volt_max    = v->volt_max;
    if (m & GW_PATCH_AMP)         dst->amp_max_x10 = v->amp_max_x10;
    if (m & GW_PATCH_WATT)        dst->watt_max    = v->watt_max;
    if (m & GW_PATCH_TEMP)        dst->temp_max    = v->temp_max;
    if (m & GW_PATCH_HUM)         dst->hum_max     = v->hum_max;

    if (m & GW_PATCH_VOLT_EN) {
        if (v->en_mask & GW_LIMIT_MASK_VOLT) dst->en_mask |= GW_LIMIT_MASK_VOLT;
        else dst->en_mask &= (uint8_t)~GW_LIMIT_MASK_VOLT;
    }
    if (m & GW_PATCH_AMP_EN) {
        if (v->en_mask & GW_LIMIT_MASK_AMP) dst->en_mask |= GW_LIMIT_MASK_AMP;
        else dst->en_mask &= (uint8_t)~GW_LIMIT_MASK_AMP;
    }
    if (m & GW_PATCH_WATT_EN) {
        if (v->en_mask & GW_LIMIT_MASK_WATT) dst->en_mask |= GW_LIMIT_MASK_WATT;
        else dst->en_mask &= (uint8_t)~GW_LIMIT_MASK_WATT;
    }
    if (m & GW_PATCH_TEMP_EN) {
        if (v->en_mask & GW_LIMIT_MASK_TEMP) dst->en_mask |= GW_LIMIT_MASK_TEMP;
        else dst->en_mask &= (uint8_t)~GW_LIMIT_MASK_TEMP;
    }
    if (m & GW_PATCH_HUM_EN) {
        if (v->en_mask & GW_LIMIT_MASK_HUM) dst->en_mask |= GW_LIMIT_MASK_HUM;
        else dst->en_mask &= (uint8_t)~GW_LIMIT_MASK_HUM;
    }
    if (m & GW_PATCH_BUZZER)      dst->buzzer      = v->buzzer ? 1U : 0U;
    if (m & GW_PATCH_BUZZER_NODE) dst->buzzer_node = v->buzzer_node ? 1U : 0U;

    gw_limits_clamp(dst);
}

bool gw_limits_equal(const gw_limits_t *left, const gw_limits_t *right)
{
    if (left == NULL || right == NULL) return false;
    for (int id = 0; id < LIM_COUNT; ++id) {
        if (gw_limit_get(left, (gw_limit_id_t)id) != gw_limit_get(right, (gw_limit_id_t)id)) {
            return false;
        }
    }
    return true;
}

int gw_limit_step(gw_limit_id_t id, int value, int direction)
{
    if (id == LIM_BUZZER || id == LIM_BUZZER_NODE) return value ? 0 : 1;
    return clamp_val(id, value + (direction >= 0 ? step_values[id] : -step_values[id]));
}
