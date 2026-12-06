#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_config.h"
#include "gw_limits.h"

#define GW_PACKET_MAGIC              0xA5U
#define GW_TELEMETRY_PACKET_SIZE     25U
#define GW_TELEMETRY_PACKET_SIZE_V2  26U /* Them 1 byte relay_state truoc CRC16 */
#define GW_MSG_CONFIG                0xC1U
#define GW_MSG_CONFIG_ACK            0xC2U
#define GW_MSG_HEARTBEAT             0xC3U
#define GW_MSG_HEARTBEAT_ACK         0xC4U
#define GW_CONFIG_FRAME_SIZE         25U
#define GW_CONTROL_REPLY_SIZE         8U
#define GW_HEARTBEAT_FRAME_SIZE       7U
#define GW_REPLY_OK                   0U

/* Bitmask byte 22 trong goi 0xC1 (tuong thich nguoc bit0 = buzzer_node) */
#define GW_CTRL_BUZZER               (1U << 0)
#define GW_CTRL_RELAY_ON             (1U << 1)
#define GW_CTRL_AUTO_CUT             (1U << 2)
#define GW_CTRL_RESET_TRIP           (1U << 3)

/* Bit trang thai Relay thuc te trong goi telemetry V2 (26 byte) */
#define GW_RELAY_ST_ON               (1U << 0)
#define GW_RELAY_ST_TRIPPED          (1U << 1)

/* Bit loi cam bien tu byte status cua STM32 */
#define GW_STM_ST_OVER_CURRENT   (1U << 0)
#define GW_STM_ST_OVER_TEMP      (1U << 1)
#define GW_STM_ST_PZEM_FAIL      (1U << 2)
#define GW_STM_ST_WDG_RESET      (1U << 3)
#define GW_STM_ST_DHT_FAIL       (1U << 4)
#define GW_STM_ST_OVER_VOLTAGE   (1U << 5)
#define GW_STM_ST_OVER_POWER     (1U << 6)
#define GW_STM_ST_OVER_HUMIDITY  (1U << 7)

/* Bit loi cam bien gui sang HMI (tach rieng khoi bit nguong/WDG) */
#define GW_HMI_ST_PZEM_ERR       (1U << 0)
#define GW_HMI_ST_DHT_ERR        (1U << 1)

/* Bit canh bao vuot nguong (khop 1:1 voi GW_LIMIT_MASK_*) */
#define GW_ALERT_VOLTAGE         (1U << 0)
#define GW_ALERT_CURRENT         (1U << 1)
#define GW_ALERT_POWER           (1U << 2)
#define GW_ALERT_TEMPERATURE     (1U << 3)
#define GW_ALERT_HUMIDITY        (1U << 4)

typedef struct {
    uint8_t  node_id;
    uint16_t seq;
    uint16_t voltage_v;
    uint32_t current_ma;
    uint32_t power_mw;
    uint32_t energy_wh;
    int16_t  temperature_c;
    uint16_t humidity_percent;
    uint8_t  status;
    uint8_t  relay_state;
    bool     has_relay_state;
} gw_telemetry_t;

typedef struct {
    bool     has_sequence;
    uint16_t last_sequence;
    uint32_t lost_packets;
} gw_rx_state_t;

typedef enum {
    GW_SEQUENCE_NEW,
    GW_SEQUENCE_DUPLICATE,
    GW_SEQUENCE_STALE,
} gw_sequence_result_t;

typedef struct {
    uint8_t  node_id;
    uint16_t seq;
    uint8_t  status;
} gw_control_ack_t;

typedef struct {
    uint8_t  node_id;
    uint16_t seq;
} gw_heartbeat_t;

bool gw_node_id_valid(uint8_t node_id);
uint8_t gw_map_hmi_sensor_status(uint8_t stm_status);
bool gw_decode_packet(const uint8_t *packet, size_t length, gw_telemetry_t *out);
uint8_t gw_alert_mask_with_limits(const gw_telemetry_t *telemetry, const gw_limits_t *limits);
gw_sequence_result_t gw_accept_sequence(gw_rx_state_t *state, uint16_t sequence);
size_t gw_encode_config(uint8_t *frame, size_t capacity, uint8_t node_id,
                        uint16_t sequence, const gw_limits_t *limits,
                        uint8_t relay_ctrl_flags);
size_t gw_encode_heartbeat(uint8_t *frame, size_t capacity, uint8_t node_id,
                           uint8_t type, uint16_t sequence);
bool gw_decode_control_ack(const uint8_t *frame, size_t length,
                           uint8_t expected_type, gw_control_ack_t *out);
bool gw_decode_heartbeat(const uint8_t *frame, size_t length,
                         uint8_t expected_type, gw_heartbeat_t *out);
