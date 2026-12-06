idf_component_register(SRCS "gw_ota.c" "gw_ota_manifest.c"
                       INCLUDE_DIRS "include"
                       REQUIRES app_update board_config mbedtls)
