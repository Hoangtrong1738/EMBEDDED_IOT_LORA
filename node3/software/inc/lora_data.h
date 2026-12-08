/*
 * lora_data.h
 *
 *  Created on: Oct 26, 2026
 *      Author: Admin
 */

#ifndef SRC_LORA_DATA_H_
#define SRC_LORA_DATA_H_
#include "stdint.h"
#include "types.h"

/* Dinh danh Node (doi thanh 2..4 khi nap cho Node 02..04) */
#ifndef Node_ID
#define Node_ID 3
#endif

#define PKT_MAGIC              0xA5
#define MSG_NODE_CONFIG        0xC1 /* Ma lenh gateway gui nguong & cau hinh xuong node. */
#define MSG_NODE_CONFIG_ACK    0xC2 /* Ma phan hoi node xac nhan lenh cau hinh. */
#define MSG_NODE_HEARTBEAT     0xC3
#define MSG_NODE_HEARTBEAT_ACK 0xC4

#define NODE_CONFIG_FRAME_SIZE    25U
#define NODE_CONTROL_REPLY_SIZE    8U
#define NODE_HEARTBEAT_FRAME_SIZE  7U
#define NODE_REPLY_OK              0U
#define NODE_REPLY_INVALID         1U

/* Bit trang thai telemetry (Node -> Gateway) */
#define ST_OVER_CURRENT   (1 << 0) // qua dong
#define ST_OVER_TEMP      (1 << 1) // qua nhiet do
#define ST_PZEM_FAIL      (1 << 2) // PZEM khong hoat dong
#define ST_WDG_RESET      (1 << 3) // NODE vua reset do WDG
#define ST_DHT_FAIL       (1 << 4) // loi cam bien DHT11
#define ST_OVER_VOLTAGE   (1 << 5)
#define ST_OVER_POWER     (1 << 6)
#define ST_OVER_HUMIDITY  (1 << 7)

#define ST_OVER_ANY_MASK  (ST_OVER_CURRENT | ST_OVER_TEMP | ST_OVER_VOLTAGE | \
                           ST_OVER_POWER | ST_OVER_HUMIDITY)
#define ST_RELAY_TRIP_MASK (ST_OVER_CURRENT | ST_OVER_TEMP | ST_OVER_VOLTAGE | \
                            ST_OVER_POWER)

/* Bitmask dieu khien trong byte control_flags (byte 22 cua khung 0xC1, tuong thich nguoc bit0) */
#define NODE_CTRL_BUZZER      (1U << 0) /* 1 = bat coi Node (PC14) */
#define NODE_CTRL_RELAY_ON    (1U << 1) /* 1 = dong Relay (PB12), 0 = ngat Relay */
#define NODE_CTRL_AUTO_CUT    (1U << 2) /* 1 = tu ngat Relay khi qua tai/qua ap/qua nhiet */
#define NODE_CTRL_RESET_TRIP  (1U << 3) /* 1 = xoa khoa tu ngat de dong lai Relay */

/* Bit trang thai Relay thuc te trong goi telemetry (Node -> Gateway) */
#define NODE_RELAY_ST_ON       (1U << 0) /* 1 = Relay PB12 dang DONG */
#define NODE_RELAY_ST_TRIPPED  (1U << 1) /* 1 = Da tu ngat bao ve do qua tai */

/* Bitmask bat/tat kiem tra tung nguong (khop voi Gateway/HMI/Node-RED) */
#define NODE_EN_VOLT      (1U << 0)
#define NODE_EN_AMP       (1U << 1)
#define NODE_EN_WATT      (1U << 2)
#define NODE_EN_TEMP      (1U << 3)
#define NODE_EN_HUM       (1U << 4)
#define NODE_EN_ALL       0x1FU

/* -------------------------------------------------------------------------- */
/* IO port and pin of LoRa */

#define LORA_NSS_PORT GPIOA
#define LORA_NSS_PIN  GPIO_PIN_4
#define LORA_RST_PORT GPIOB
#define LORA_RST_PIN  GPIO_PIN_0
#define DIO0_PORT     GPIOB
#define DIO0_PIN      GPIO_PIN_1
#define DIO1_PORT     GPIOB
#define DIO1_PIN      GPIO_PIN_10

typedef struct __attribute__((packed))
{
    u8  magic;
    u8  node_id;
    u16 seq;
    u16 volt;
    u32 mA;
    u32 pwr;
    u32 Wh;
    i16 temp;
    u16 hum;
    u8  status;
    u8  relay_state;
    u16 crc16;
} lora_data_pkt_t;

typedef struct __attribute__((packed))
{
    u8  magic;
    u8  node_id;
    u16 seq;
} ack_t;

/* Goi lenh Gateway -> Node de doi nguong, chu ky gui, en_mask, coi & Relay (25 byte) */
typedef struct __attribute__((packed))
{
    u8  magic;
    u8  type;
    u8  node_id;
    u16 seq;
    u16 voltage_limit;
    u32 current_limit_ma;
    u32 power_limit_mw;
    i16 temp_limit;
    u16 hum_limit;
    u16 period_s;
    u8  en_mask;
    u8  control_flags;
    u16 crc16;
} node_config_cmd_t;

/* ACK cau hinh Node -> Gateway */
typedef struct __attribute__((packed))
{
    u8  magic;
    u8  type;
    u8  node_id;
    u16 seq;
    u8  status; // 0: OK, 1: loi
    u16 crc16;
} node_config_ack_t;

typedef struct __attribute__((packed))
{
    u8  magic;
    u8  type;
    u8  node_id;
    u16 seq;
    u16 crc16;
} node_heartbeat_t;

u16 crc16_modbus(const u8 *d, u8 len);
u8 lora_decode_config(const u8 *frame, u8 length, node_config_cmd_t *config);
u8 lora_decode_heartbeat(const u8 *frame, u8 length, u8 expected_type,
                         node_heartbeat_t *heartbeat);
u8 lora_encode_control_reply(u8 *frame, u8 capacity, u8 type, u16 seq,
                             u8 status);
u8 lora_encode_heartbeat(u8 *frame, u8 capacity, u8 type, u16 seq);
u8 node_init(void);
#endif /* SRC_LORA_DATA_H_ */
