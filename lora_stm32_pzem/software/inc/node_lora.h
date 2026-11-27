#ifndef NODE_LORA_H
#define NODE_LORA_H
#include "types.h"
#define USE_IWDG 1
#define ACK_RETRIES 3

#define ACK_ENABLED 1

typedef struct
{
    u8 pzem_valid;
    u8 pzem_fail;
    u8 dht_ok;
    u8 dht_fail;
    u8 lora_ok;
    u8 ack_fail; // số lần gửi không nhận được ACK liên tiếp
    u8 wdg_reset;
    u16 voltage_limit;
    u32 current_limit;
    u32 power_limit;
    i16 temp_limit;
    u16 hum_limit;
}node_state_t;
#endif /* NODE_LORA_H */