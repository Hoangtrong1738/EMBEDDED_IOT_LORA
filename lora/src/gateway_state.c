#include "gateway_state.h"

#include <string.h>

uint32_t gateway_state_offline_timeout_ms(uint16_t period_s)
{
    uint32_t dyn = (uint32_t)period_s * 1500U;
    return (dyn > GW_OFFLINE_MIN_MS) ? dyn : GW_OFFLINE_MIN_MS;
}

void gateway_state_init(gateway_state_t *state, bool provisioned, uint32_t now_ms)
{
    if (state == NULL) return;
    memset(state, 0, sizeof(*state));
    state->provisioned = provisioned;
    state->last_seen_ms = now_ms;
    state->last_heartbeat_ms = now_ms;
}

gw_sequence_result_t gateway_state_on_telemetry(gateway_state_t *state,
                                                 uint16_t sequence,
                                                 uint32_t now_ms)
{
    gw_sequence_result_t result = gw_accept_sequence(&state->rx, sequence);
    if (result == GW_SEQUENCE_STALE) return result;
    state->provisioned = true;
    state->last_seen_ms = now_ms;
    state->last_heartbeat_ms = now_ms;
    state->heartbeat_waiting = false;
    state->has_seen_node = true;
    return result;
}

bool gateway_state_online(const gateway_state_t *state, uint16_t period_s, uint32_t now_ms)
{
    if (state == NULL || !state->has_seen_node) return false;
    return (uint32_t)(now_ms - state->last_seen_ms) < gateway_state_offline_timeout_ms(period_s);
}

bool gateway_state_offline_due(const gateway_state_t *state, uint16_t period_s, uint32_t now_ms)
{
    if (state == NULL || !state->provisioned || gateway_state_online(state, period_s, now_ms)) {
        return false;
    }
    return (uint32_t)(now_ms - state->last_seen_ms) >= gateway_state_offline_timeout_ms(period_s);
}

bool gateway_state_heartbeat_due(const gateway_state_t *state, uint16_t period_s, uint32_t now_ms)
{
    if (state == NULL || !state->provisioned) return false;
    const bool online = gateway_state_online(state, period_s, now_ms);
    if (online) {
        /* Chi ping 0xC3 khi Node im lang vuot qua chu ky telemetry (co tre 1.5s),
         * khong ban thua khi Node dang gui Telemetry deu dan. */
        uint32_t silence_ms = (uint32_t)period_s * 1000U + 1500U;
        if (silence_ms < GW_HEARTBEAT_PERIOD_MS) silence_ms = GW_HEARTBEAT_PERIOD_MS;
        if (silence_ms > GW_HEARTBEAT_ONLINE_MAX_MS) silence_ms = GW_HEARTBEAT_ONLINE_MAX_MS;
        return (uint32_t)(now_ms - state->last_seen_ms) >= silence_ms &&
               (uint32_t)(now_ms - state->last_heartbeat_ms) >= GW_HEARTBEAT_PERIOD_MS;
    }
    /* Node dang offline: gian chu ky tham do 0xC3 len 15s de tranh chiem song LoRa */
    return (uint32_t)(now_ms - state->last_heartbeat_ms) >= GW_HEARTBEAT_OFFLINE_PERIOD_MS;
}

uint16_t gateway_state_begin_heartbeat(gateway_state_t *state, uint32_t now_ms)
{
    state->last_heartbeat_ms = now_ms;
    state->heartbeat_sequence = ++state->control_sequence;
    state->heartbeat_waiting = true;
    return state->heartbeat_sequence;
}

bool gateway_state_accept_heartbeat(gateway_state_t *state, uint16_t sequence,
                                    uint32_t now_ms)
{
    if (state == NULL || !state->heartbeat_waiting ||
        sequence != state->heartbeat_sequence) {
        return false;
    }
    state->heartbeat_waiting = false;
    state->provisioned = true;
    state->last_seen_ms = now_ms;
    state->has_seen_node = true;
    return true;
}

uint16_t gateway_state_queue_config(gateway_state_t *state)
{
    if (state == NULL) return 0U;
    state->config_sequence = ++state->control_sequence;
    state->config_pending = true;
    state->config_synced = false;
    return state->config_sequence;
}

bool gateway_state_config_pending(const gateway_state_t *state,
                                  uint16_t *sequence)
{
    if (state == NULL || !state->config_pending) return false;
    if (sequence != NULL) *sequence = state->config_sequence;
    return true;
}

bool gateway_state_accept_config_ack(gateway_state_t *state,
                                     uint16_t sequence)
{
    if (state == NULL || !state->config_pending ||
        sequence != state->config_sequence) {
        return false;
    }
    state->config_pending = false;
    state->config_synced = true;
    return true;
}
