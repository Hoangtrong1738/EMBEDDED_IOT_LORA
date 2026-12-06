#include "gw_ota.h"

#include <string.h>

#include "esp_ota_ops.h"

static gw_ota_status_t s_status = { .state = GW_OTA_IDLE };
static gw_ota_status_callback_t s_callback;
static void *s_callback_context;

static void notify_status(void)
{
    if (s_callback != NULL) s_callback(&s_status, s_callback_context);
}

esp_err_t gw_ota_init(void)
{
    memset(&s_status, 0, sizeof(s_status));
    s_status.state = GW_OTA_IDLE;
    return ESP_OK;
}

esp_err_t gw_ota_check_async(void) { return ESP_ERR_NOT_SUPPORTED; }

esp_err_t gw_ota_start_async(gw_ota_transport_t transport)
{
    (void)transport;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t gw_ota_get_status(gw_ota_status_t *out_status)
{
    if (out_status == NULL) return ESP_ERR_INVALID_ARG;
    *out_status = s_status;
    return ESP_OK;
}

esp_err_t gw_ota_set_status_callback(gw_ota_status_callback_t callback, void *context)
{
    s_callback = callback;
    s_callback_context = context;
    notify_status();
    return ESP_OK;
}

esp_err_t gw_ota_mark_running_image_valid(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (running == NULL) return ESP_ERR_NOT_FOUND;

    const esp_err_t err = esp_ota_get_state_partition(running, &state);
    if (err == ESP_ERR_NOT_FOUND || err == ESP_ERR_NOT_SUPPORTED) return ESP_OK;
    if (err != ESP_OK) return err;
    if (state != ESP_OTA_IMG_PENDING_VERIFY) return ESP_OK;

    const esp_err_t mark_err = esp_ota_mark_app_valid_cancel_rollback();
    if (mark_err == ESP_OK) {
        s_status.state = GW_OTA_BOOT_VALID;
        notify_status();
    }
    return mark_err;
}
