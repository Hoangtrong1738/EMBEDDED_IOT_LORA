#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "hmi_model.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Khoi tao UART2 (RX=16, TX=17, 115200 8N1) va chay task doc/watchdog tren Core 0 */
esp_err_t hmi_proto_start(void);

/* Parse 1 dong ASCII CSV nhan duoc tu Gateway (ho tro tuy chon checksum *XX) */
bool hmi_proto_process_line(const char *line, uint32_t now_ms);

/* Cac lenh gui 2 chieu HMI -> Gateway qua UART2 */
esp_err_t hmi_proto_send_sync(void);
esp_err_t hmi_proto_send_set(uint8_t node_id, const hmi_node_limits_t *lim);
esp_err_t hmi_proto_send_rlyset(uint8_t node_id, const hmi_relay_t *relay);
esp_err_t hmi_proto_send_gwset(const hmi_gw_limits_t *lim);
esp_err_t hmi_proto_send_netset(hmi_net_mode_t mode, bool mqtt_en, bool gw_bz,
                                hmi_net_action_t action);
esp_err_t hmi_proto_send_wifiset(const char *ssid, const char *pass);
esp_err_t hmi_proto_send_wifiscan(void);
esp_err_t hmi_proto_send_alarm_clear(uint8_t src);

#ifdef __cplusplus
}
#endif
