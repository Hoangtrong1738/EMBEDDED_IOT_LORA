idf_component_register(SRCS "gw_limits.c" "gw_nvs.c"
                       INCLUDE_DIRS "include"
                       REQUIRES board_config
                       PRIV_REQUIRES nvs_flash log)
