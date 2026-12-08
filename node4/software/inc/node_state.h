#ifndef NODE_STATE_H
#define NODE_STATE_H

#include "lora_data.h"

typedef struct {
    u16 voltage_limit_v;
    u32 current_limit_ma;
    u32 power_limit_mw;
    i16 temperature_limit_c;
    u16 humidity_limit_percent;
    u16 period_s;
    u8  en_mask;
    u8  buzzer_node;
    u8  relay_cmd;       /* 0 = NGAT Relay, 1 = DONG Relay */
    u8  relay_auto_cut;  /* 1 = Tu ngat Relay khi vuot nguong dien/nhiet */
} node_limits_t;

typedef struct {
    u16 voltage_v;
    u32 current_ma;
    u32 power_mw;
    u32 energy_wh;
    i16 temperature_c;
    u16 humidity_percent;
    u8  status;
    u8  relay_state;     /* bit0 = NODE_RELAY_ST_ON, bit1 = NODE_RELAY_ST_TRIPPED */
} node_snapshot_t;

typedef struct {
    node_snapshot_t sample;
    node_limits_t   limits;
    u8              published_status;
    u8              published_relay_state;
    u8              relay_tripped;
} node_state_t;

void node_state_init(node_state_t *state);
void node_state_set_wdg_reset(node_state_t *state, u8 flag);
void node_state_update_dht(node_state_t *state, u8 valid, i16 temperature_c,
                           u16 humidity_percent);
void node_state_update_power(node_state_t *state, u16 voltage_v,
                             u32 current_ma, u32 power_mw, u32 energy_wh,
                             u8 valid);
void node_state_apply_limits(node_state_t *state, const node_limits_t *limits,
                             u8 reset_trip);
u8 node_state_evaluate(node_state_t *state);
void node_state_snapshot(const node_state_t *state, node_snapshot_t *snapshot);

#endif
