idf_component_register(SRCS "hmi_model.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES freertos log esp_timer nvs_flash)
