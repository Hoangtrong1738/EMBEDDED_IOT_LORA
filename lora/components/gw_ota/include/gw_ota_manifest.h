#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define GW_OTA_IMAGE_MAX_BYTES (5U * 1024U * 1024U)
#define GW_OTA_MANIFEST_MAX_BYTES 1024U
#define GW_OTA_VERSION_MAX_LEN 32U
#define GW_OTA_KEY_ID_MAX_LEN 32U
#define GW_OTA_URL_MAX_LEN 256U
#define GW_OTA_SHA256_HEX_LEN 64U
#define GW_OTA_NOTES_MAX_LEN 160U
#define GW_OTA_SIGNATURE_MAX_LEN 160U
#define GW_OTA_SIGNATURE_MAX_BYTES 96U

typedef struct {
    char version[GW_OTA_VERSION_MAX_LEN];
    char image_url[GW_OTA_URL_MAX_LEN];
    uint32_t image_size;
    char sha256_hex[GW_OTA_SHA256_HEX_LEN + 1U];
    char min_version[GW_OTA_VERSION_MAX_LEN];
    char release_notes[GW_OTA_NOTES_MAX_LEN];
} gw_ota_manifest_t;

bool gw_ota_version_is_newer(const char *candidate, const char *running);
esp_err_t gw_ota_manifest_parse_and_verify(const char *json, size_t length,
                                           const char *running_version,
                                           gw_ota_manifest_t *out);
