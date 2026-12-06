#include "gw_ota_manifest.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "board_config.h"
#include "mbedtls/base64.h"
#include "mbedtls/md.h"
#include "mbedtls/pk.h"
#include "psa/crypto.h"

static bool parse_version(const char *text, uint32_t parts[3])
{
    if (text == NULL || *text == '\0') return false;

    for (size_t part = 0; part < 3U; ++part) {
        uint32_t value = 0U;
        size_t digits = 0U;

        while (isdigit((unsigned char)*text)) {
            if (value > 6553U) return false;
            value = (value * 10U) + (uint32_t)(*text - '0');
            ++text;
            ++digits;
        }

        if (digits == 0U || value > 65535U) return false;
        parts[part] = value;

        if (part < 2U) {
            if (*text != '.') return false;
            ++text;
        }
    }

    return *text == '\0';
}

bool gw_ota_version_is_newer(const char *candidate, const char *running)
{
    uint32_t candidate_parts[3];
    uint32_t running_parts[3];

    if (!parse_version(candidate, candidate_parts) ||
        !parse_version(running, running_parts)) return false;

    for (size_t index = 0; index < 3U; ++index) {
        if (candidate_parts[index] != running_parts[index]) {
            return candidate_parts[index] > running_parts[index];
        }
    }

    return false;
}

static bool is_token_character(char value)
{
    return isalnum((unsigned char)value) || value == '-' || value == '_';
}

static bool is_text_character(char value)
{
    return value >= 0x20 && value <= 0x7e && value != '"' && value != '\\';
}

static bool is_base64_character(char value)
{
    return isalnum((unsigned char)value) || value == '+' || value == '/' || value == '=';
}

static bool is_lower_hex_string(const char *value)
{
    if (strlen(value) != GW_OTA_SHA256_HEX_LEN) return false;
    for (size_t index = 0; index < GW_OTA_SHA256_HEX_LEN; ++index) {
        if (!(isdigit((unsigned char)value[index]) ||
              (value[index] >= 'a' && value[index] <= 'f'))) return false;
    }
    return true;
}

static bool consume_literal(const char **cursor, const char *literal)
{
    const size_t length = strlen(literal);
    if (strncmp(*cursor, literal, length) != 0) return false;
    *cursor += length;
    return true;
}

static bool consume_string(const char **cursor, char *destination,
                           size_t destination_size, bool (*allowed)(char))
{
    size_t length = 0U;
    if (**cursor != '"') return false;
    ++*cursor;

    while (**cursor != '\0' && **cursor != '"') {
        if (length + 1U >= destination_size || !allowed(**cursor)) return false;
        destination[length++] = **cursor;
        ++*cursor;
    }

    if (**cursor != '"' || length == 0U) return false;
    destination[length] = '\0';
    ++*cursor;
    return true;
}

static bool consume_decimal(const char **cursor, uint32_t *value)
{
    uint32_t result = 0U;
    size_t digits = 0U;

    while (isdigit((unsigned char)**cursor)) {
        if (result > 429496729U) return false;
        result = (result * 10U) + (uint32_t)(**cursor - '0');
        ++*cursor;
        ++digits;
    }

    if (digits == 0U) return false;
    *value = result;
    return true;
}

static bool parse_manifest(const char *json, gw_ota_manifest_t *out,
                           char *key_id, char *signature)
{
    const char *cursor = json;
    if (!consume_literal(&cursor, "{\"key_id\":")) return false;
    if (!consume_string(&cursor, key_id, GW_OTA_KEY_ID_MAX_LEN, is_token_character)) return false;
    if (!consume_literal(&cursor, ",\"version\":")) return false;
    if (!consume_string(&cursor, out->version, sizeof(out->version), is_token_character)) return false;
    if (!consume_literal(&cursor, ",\"image_url\":")) return false;
    if (!consume_string(&cursor, out->image_url, sizeof(out->image_url), is_text_character)) return false;
    if (strncmp(out->image_url, "https://", 8U) != 0) return false;
    if (!consume_literal(&cursor, ",\"image_size\":")) return false;
    if (!consume_decimal(&cursor, &out->image_size)) return false;
    if (!consume_literal(&cursor, ",\"sha256\":")) return false;
    if (!consume_string(&cursor, out->sha256_hex, sizeof(out->sha256_hex), is_text_character)) return false;
    if (!consume_literal(&cursor, ",\"min_version\":")) return false;
    if (!consume_string(&cursor, out->min_version, sizeof(out->min_version), is_token_character)) return false;
    if (!consume_literal(&cursor, ",\"release_notes\":")) return false;
    if (!consume_string(&cursor, out->release_notes, sizeof(out->release_notes), is_text_character)) return false;
    if (!consume_literal(&cursor, ",\"signature\":")) return false;
    if (!consume_string(&cursor, signature, GW_OTA_SIGNATURE_MAX_LEN, is_base64_character)) return false;
    return consume_literal(&cursor, "}") && *cursor == '\0';
}

static esp_err_t verify_signature(const gw_ota_manifest_t *manifest,
                                  const char *key_id, const char *signature)
{
    if (GW_OTA_RELEASE_KEY_ID[0] == '\0' ||
        GW_OTA_RELEASE_PUBLIC_KEY_PEM[0] == '\0' ||
        strcmp(key_id, GW_OTA_RELEASE_KEY_ID) != 0) return ESP_ERR_INVALID_STATE;

    char canonical[GW_OTA_MANIFEST_MAX_BYTES];
    const int canonical_length = snprintf(canonical, sizeof(canonical),
                                           "{\"version\":\"%s\",\"image_url\":\"%s\","
                                           "\"image_size\":%" PRIu32 ",\"sha256\":\"%s\","
                                           "\"min_version\":\"%s\",\"release_notes\":\"%s\"}",
                                           manifest->version, manifest->image_url, manifest->image_size,
                                           manifest->sha256_hex, manifest->min_version,
                                           manifest->release_notes);
    if (canonical_length < 0 || (size_t)canonical_length >= sizeof(canonical)) return ESP_ERR_INVALID_SIZE;

    unsigned char digest[32];
    const mbedtls_md_info_t *sha256 = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (sha256 == NULL || mbedtls_md(sha256, (const unsigned char *)canonical,
                                     (size_t)canonical_length, digest) != 0) return ESP_FAIL;

    size_t signature_size = 0U;
    const int measure_result = mbedtls_base64_decode(NULL, 0U, &signature_size,
                                                     (const unsigned char *)signature,
                                                     strlen(signature));
    if ((measure_result != MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL && measure_result != 0) ||
        signature_size == 0U || signature_size > GW_OTA_SIGNATURE_MAX_BYTES) return ESP_ERR_INVALID_ARG;

    unsigned char signature_bytes[GW_OTA_SIGNATURE_MAX_BYTES];
    if (mbedtls_base64_decode(signature_bytes, sizeof(signature_bytes), &signature_size,
                              (const unsigned char *)signature, strlen(signature)) != 0) return ESP_ERR_INVALID_ARG;

    mbedtls_pk_context public_key;
    mbedtls_pk_init(&public_key);
    const int parse_result = mbedtls_pk_parse_public_key(&public_key,
                                                          (const unsigned char *)GW_OTA_RELEASE_PUBLIC_KEY_PEM,
                                                          strlen(GW_OTA_RELEASE_PUBLIC_KEY_PEM) + 1U);
    if (parse_result != 0 ||
        !mbedtls_pk_can_do_psa(&public_key, MBEDTLS_PK_ALG_ECDSA(PSA_ALG_SHA_256),
                               PSA_KEY_USAGE_VERIFY_HASH)) {
        mbedtls_pk_free(&public_key);
        return ESP_ERR_INVALID_STATE;
    }

    const int verify_result = mbedtls_pk_verify(&public_key, MBEDTLS_MD_SHA256,
                                                digest, sizeof(digest),
                                                signature_bytes, signature_size);
    mbedtls_pk_free(&public_key);
    return verify_result == 0 ? ESP_OK : ESP_ERR_INVALID_CRC;
}

esp_err_t gw_ota_manifest_parse_and_verify(const char *json, size_t length,
                                           const char *running_version,
                                           gw_ota_manifest_t *out)
{
    if (json == NULL || running_version == NULL || out == NULL ||
        length == 0U || length >= GW_OTA_MANIFEST_MAX_BYTES ||
        memchr(json, '\0', length) != NULL) return ESP_ERR_INVALID_ARG;

    char bounded_json[GW_OTA_MANIFEST_MAX_BYTES];
    memcpy(bounded_json, json, length);
    bounded_json[length] = '\0';

    gw_ota_manifest_t parsed = {0};
    char key_id[GW_OTA_KEY_ID_MAX_LEN] = {0};
    char signature[GW_OTA_SIGNATURE_MAX_LEN] = {0};
    if (!parse_manifest(bounded_json, &parsed, key_id, signature)) return ESP_ERR_INVALID_ARG;
    if (parsed.image_size == 0U || parsed.image_size > GW_OTA_IMAGE_MAX_BYTES ||
        !parse_version(parsed.version, (uint32_t[3]){0}) ||
        !parse_version(parsed.min_version, (uint32_t[3]){0}) ||
        !is_lower_hex_string(parsed.sha256_hex)) return ESP_ERR_INVALID_ARG;
    if (!gw_ota_version_is_newer(parsed.version, running_version) ||
        gw_ota_version_is_newer(parsed.min_version, running_version)) return ESP_ERR_INVALID_STATE;

    const esp_err_t verify_error = verify_signature(&parsed, key_id, signature);
    if (verify_error != ESP_OK) return verify_error;
    *out = parsed;
    return ESP_OK;
}
