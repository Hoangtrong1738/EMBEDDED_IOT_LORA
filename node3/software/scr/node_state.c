#include "node_state.h"

#include <string.h>

void node_state_init(node_state_t *state)
{
    if (state == 0) return;
    memset(state, 0, sizeof(*state));
    state->limits.voltage_limit_v        = 250U;
    state->limits.current_limit_ma       = 10000U;
    state->limits.power_limit_mw         = 2000000U;
    state->limits.temperature_limit_c    = 60;
    state->limits.humidity_limit_percent = 90U;
    state->limits.period_s               = 10U;
    state->limits.en_mask                = NODE_EN_ALL;
    state->limits.buzzer_node            = 1U;
    /* Mac dinh ngat Relay luc moi khoi dong (an toan) cho toi khi Gateway dong bo 0xC1 */
    state->limits.relay_cmd              = 0U;
    state->limits.relay_auto_cut         = 1U;
    state->sample.status                 = ST_DHT_FAIL | ST_PZEM_FAIL;
    state->sample.relay_state            = 0U;
    state->published_status              = state->sample.status;
    state->published_relay_state         = 0U;
    state->relay_tripped                 = 0U;
}

void node_state_set_wdg_reset(node_state_t *state, u8 flag)
{
    if (state == 0) return;
    if (flag) {
        state->sample.status |= ST_WDG_RESET;
    } else {
        state->sample.status &= (u8)~ST_WDG_RESET;
    }
}

void node_state_update_dht(node_state_t *state, u8 valid, i16 temperature_c,
                           u16 humidity_percent)
{
    if (state == 0) return;
    if (valid) {
        state->sample.temperature_c    = temperature_c;
        state->sample.humidity_percent = humidity_percent;
        state->sample.status &= (u8)~ST_DHT_FAIL;
    } else {
        state->sample.temperature_c    = 0;
        state->sample.humidity_percent = 0U;
        state->sample.status |= ST_DHT_FAIL;
    }
}

void node_state_update_power(node_state_t *state, u16 voltage_v,
                             u32 current_ma, u32 power_mw, u32 energy_wh,
                             u8 valid)
{
    if (state == 0) return;
    state->sample.voltage_v  = voltage_v;
    state->sample.current_ma = current_ma;
    state->sample.power_mw   = power_mw;
    state->sample.energy_wh  = energy_wh;
    if (valid) state->sample.status &= (u8)~ST_PZEM_FAIL;
    else state->sample.status |= ST_PZEM_FAIL;
}

void node_state_apply_limits(node_state_t *state, const node_limits_t *limits,
                             u8 reset_trip)
{
    if (state == 0 || limits == 0) return;
    state->limits = *limits;
    if (state->limits.period_s < 1U) state->limits.period_s = 10U;
    if (state->limits.period_s > 3600U) state->limits.period_s = 3600U;
    state->limits.en_mask &= NODE_EN_ALL;
    state->limits.buzzer_node    = state->limits.buzzer_node ? 1U : 0U;
    state->limits.relay_cmd      = state->limits.relay_cmd ? 1U : 0U;
    state->limits.relay_auto_cut = state->limits.relay_auto_cut ? 1U : 0U;

    /* Tat relay, tat bao ve, hoac nhan co reset_trip deu mo khoa trang thai tripped */
    if (!state->limits.relay_cmd || !state->limits.relay_auto_cut || reset_trip) {
        state->relay_tripped = 0U;
    }
}

u8 node_state_evaluate(node_state_t *state)
{
    u8 next;
    u8 next_relay;
    u8 changed;
    if (state == 0) return 0U;

    next = state->sample.status &
           (ST_PZEM_FAIL | ST_WDG_RESET | ST_DHT_FAIL);

    /* Chi danh gia nguong dien khi PZEM hoat dong binh thuong */
    if ((next & ST_PZEM_FAIL) == 0U) {
        if ((state->limits.en_mask & NODE_EN_VOLT) &&
            state->sample.voltage_v >= state->limits.voltage_limit_v)
            next |= ST_OVER_VOLTAGE;
        if ((state->limits.en_mask & NODE_EN_AMP) &&
            state->sample.current_ma >= state->limits.current_limit_ma)
            next |= ST_OVER_CURRENT;
        if ((state->limits.en_mask & NODE_EN_WATT) &&
            state->sample.power_mw >= state->limits.power_limit_mw)
            next |= ST_OVER_POWER;
    }

    /* Chi danh gia nguong nhiet/am khi DHT11 hoat dong binh thuong */
    if ((next & ST_DHT_FAIL) == 0U) {
        if ((state->limits.en_mask & NODE_EN_TEMP) &&
            state->sample.temperature_c >= state->limits.temperature_limit_c)
            next |= ST_OVER_TEMP;
        if ((state->limits.en_mask & NODE_EN_HUM) &&
            state->sample.humidity_percent >= state->limits.humidity_limit_percent)
            next |= ST_OVER_HUMIDITY;
    }

    /* Danh gia trang thai Relay va bao ve tu ngat qua tai tai cho (< 50 ms) */
    if (!state->limits.relay_cmd) {
        state->relay_tripped = 0U;
        next_relay = 0U;
    } else {
        if (state->limits.relay_auto_cut && (next & ST_RELAY_TRIP_MASK) != 0U) {
            state->relay_tripped = 1U;
        }
        next_relay = state->relay_tripped ? NODE_RELAY_ST_TRIPPED : NODE_RELAY_ST_ON;
    }

    state->sample.status      = next;
    state->sample.relay_state = next_relay;
    changed = (u8)((next != state->published_status) ||
                   (next_relay != state->published_relay_state));
    state->published_status      = next;
    state->published_relay_state = next_relay;
    return changed;
}

void node_state_snapshot(const node_state_t *state, node_snapshot_t *snapshot)
{
    if (state == 0 || snapshot == 0) return;
    *snapshot = state->sample;
}
