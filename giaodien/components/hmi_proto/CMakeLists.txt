idf_component_register(SRCS "hmi_proto.c"
                       INCLUDE_DIRS "include"
                       REQUIRES hmi_model board_config
                       PRIV_REQUIRES esp_driver_uart esp_timer freertos log)
