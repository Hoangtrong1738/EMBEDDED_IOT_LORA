#include <unity.h>

#include <stdio.h>
#include <string.h>

#define GW_OTA_RELEASE_KEY_ID "test-p256-2026"
#define GW_OTA_RELEASE_PUBLIC_KEY_PEM \
    "-----BEGIN PUBLIC KEY-----\n" \
    "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEaxfR8uEsQkf4vOblY6RA8ncDfYEt\n" \
    "6zOg9KE5RdiYwpZP40Li/hp/m47n60p8D54WK84zV2sxXs7LtkBoN79R9Q==\n" \
    "-----END PUBLIC KEY-----\n"

#include "../../components/board_config/include/board_config.h"
#include "../../components/gw_ota/include/gw_ota_manifest.h"

#include "../../components/gw_ota/gw_ota_manifest.c"

static void make_signed_manifest(char *json, size_t json_size,
                                 const char *signature)
{
    const int written = snprintf(json, json_size,
                                 "{\"key_id\":\"%s\",\"version\":\"1.0.1\","
                                 "\"image_url\":\"https://ota.example.com/releases/1.0.1/gateway.bin\","
                                 "\"image_size\":123456,"
                                 "\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
                                 "\"min_version\":\"1.0.0\",\"release_notes\":\"stable\","
                                 "\"signature\":\"%s\"}",
                                 GW_OTA_RELEASE_KEY_ID, signature);
    TEST_ASSERT_GREATER_THAN_INT(0, written);
    TEST_ASSERT_LESS_THAN_UINT32(json_size, (size_t)written + 1U);
}

static void test_version_policy_accepts_strictly_newer_release(void)
{
    TEST_ASSERT_TRUE(gw_ota_version_is_newer("1.2.4", "1.2.3"));
    TEST_ASSERT_FALSE(gw_ota_version_is_newer("1.2.3", "1.2.3"));
    TEST_ASSERT_FALSE(gw_ota_version_is_newer("1.2.2", "1.2.3"));
}

static void test_manifest_accepts_valid_signed_canonical_release(void)
{
    char json[768];
    gw_ota_manifest_t manifest;
    make_signed_manifest(json, sizeof(json),
                         "MEUCIE1eMakVVsA6tlh58uq7kjZNvcESUe+czn+SC9fPDle/AiEAkOepnbNtRLMil1dRLY5o9A3jU8t0+j+fDJZuC24tRpw=");

    TEST_ASSERT_EQUAL(ESP_OK, gw_ota_manifest_parse_and_verify(json, strlen(json),
                                                                 "1.0.0", &manifest));
    TEST_ASSERT_EQUAL_STRING("1.0.1", manifest.version);
    TEST_ASSERT_EQUAL_UINT32(123456U, manifest.image_size);
}

static void test_manifest_rejects_missing_required_field(void)
{
    const char json[] = "{\"key_id\":\"test-p256-2026\",\"version\":\"1.0.1\"}";
    gw_ota_manifest_t manifest;
    TEST_ASSERT_NOT_EQUAL(ESP_OK, gw_ota_manifest_parse_and_verify(json, strlen(json),
                                                                     "1.0.0", &manifest));
}

static void test_manifest_rejects_image_larger_than_ota_slot(void)
{
    const char json[] = "{\"image_size\":5242881}";
    gw_ota_manifest_t manifest;
    TEST_ASSERT_NOT_EQUAL(ESP_OK, gw_ota_manifest_parse_and_verify(json, strlen(json),
                                                                     "1.0.0", &manifest));
}

static void test_manifest_rejects_malformed_sha256(void)
{
    const char json[] = "{\"sha256\":\"not-a-sha256\"}";
    gw_ota_manifest_t manifest;
    TEST_ASSERT_NOT_EQUAL(ESP_OK, gw_ota_manifest_parse_and_verify(json, strlen(json),
                                                                     "1.0.0", &manifest));
}

static void test_manifest_rejects_expired_minimum_version_policy(void)
{
    char json[768];
    gw_ota_manifest_t manifest;
    make_signed_manifest(json, sizeof(json),
                         "MEUCIE1eMakVVsA6tlh58uq7kjZNvcESUe+czn+SC9fPDle/AiEAkOepnbNtRLMil1dRLY5o9A3jU8t0+j+fDJZuC24tRpw=");
    TEST_ASSERT_NOT_EQUAL(ESP_OK, gw_ota_manifest_parse_and_verify(json, strlen(json),
                                                                     "0.9.9", &manifest));
}

static void test_manifest_rejects_unchanged_version(void)
{
    char json[768];
    gw_ota_manifest_t manifest;
    make_signed_manifest(json, sizeof(json),
                         "MEUCIE1eMakVVsA6tlh58uq7kjZNvcESUe+czn+SC9fPDle/AiEAkOepnbNtRLMil1dRLY5o9A3jU8t0+j+fDJZuC24tRpw=");
    TEST_ASSERT_NOT_EQUAL(ESP_OK, gw_ota_manifest_parse_and_verify(json, strlen(json),
                                                                     "1.0.1", &manifest));
}

static void test_manifest_rejects_modified_signature_payload(void)
{
    char json[768];
    gw_ota_manifest_t manifest;
    make_signed_manifest(json, sizeof(json),
                         "MEUCIE1eMakVVsA6tlh58uq7kjZNvcESUe+czn+SC9fPDle/AiEAkOepnbNtRLMil1dRLY5o9A3jU8t0+j+fDJZuC24tRpw=");
    char *stable = strstr(json, "stable");
    TEST_ASSERT_NOT_NULL(stable);
    memcpy(stable, "tamper", 6U);
    TEST_ASSERT_NOT_EQUAL(ESP_OK, gw_ota_manifest_parse_and_verify(json, strlen(json),
                                                                     "1.0.0", &manifest));
}

static void test_manifest_rejects_signature_for_noncanonical_payload(void)
{
    char json[768];
    gw_ota_manifest_t manifest;
    make_signed_manifest(json, sizeof(json),
                         "MEUCIQC5QHxSqcPOgqNG/Y9qnni328ux0LlXZ6Lv/Pj2D2H5JgIgI70SIWgc04uIrAfb1ltMtVnHrObJWxBf+nyNAxK9bGk=");
    TEST_ASSERT_NOT_EQUAL(ESP_OK, gw_ota_manifest_parse_and_verify(json, strlen(json),
                                                                     "1.0.0", &manifest));
}

void app_main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_version_policy_accepts_strictly_newer_release);
    RUN_TEST(test_manifest_accepts_valid_signed_canonical_release);
    RUN_TEST(test_manifest_rejects_missing_required_field);
    RUN_TEST(test_manifest_rejects_image_larger_than_ota_slot);
    RUN_TEST(test_manifest_rejects_malformed_sha256);
    RUN_TEST(test_manifest_rejects_expired_minimum_version_policy);
    RUN_TEST(test_manifest_rejects_unchanged_version);
    RUN_TEST(test_manifest_rejects_modified_signature_payload);
    RUN_TEST(test_manifest_rejects_signature_for_noncanonical_payload);
    UNITY_END();
}
