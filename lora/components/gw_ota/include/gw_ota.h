#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum {
    GW_OTA_IDLE = 0,
    GW_OTA_CHECKING,
    GW_OTA_READY,
    GW_OTA_DOWNLOADING,
    GW_OTA_VERIFYING,
    GW_OTA_PENDING_REBOOT,
    GW_OTA_REBOOTING,
    GW_OTA_BOOT_VALID,
    GW_OTA_ROLLED_BACK,
    GW_OTA_FAILED,
} gw_ota_state_t;

typedef enum {
    GW_OTA_TRANSPORT_NONE = 0,
    GW_OTA_TRANSPORT_WIFI,
    GW_OTA_TRANSPORT_4G,
} gw_ota_transport_t;

typedef struct {
    gw_ota_state_t state;
    gw_ota_transport_t transport;
    uint8_t progress_pct;
    uint32_t received_bytes;
    uint32_t total_bytes;
    int error_code;
} gw_ota_status_t;

typedef void (*gw_ota_status_callback_t)(const gw_ota_status_t *status,
                                         void *context);

esp_err_t gw_ota_init(void);
esp_err_t gw_ota_check_async(void);
esp_err_t gw_ota_start_async(gw_ota_transport_t transport);
esp_err_t gw_ota_get_status(gw_ota_status_t *out_status);
esp_err_t gw_ota_set_status_callback(gw_ota_status_callback_t callback,
                                     void *context);
esp_err_t gw_ota_mark_running_image_valid(void);
