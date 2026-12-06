idf_component_register(SRCS "main.c" "gateway_protocol.c" "gateway_state.c"
                            "gw_hmi_uart.c" "gw_net_mqtt.c" "gw_modem_a7670.c" "gw_dht11.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES board_config gw_settings gw_ota lora log gateway_alarm
                                     esp_driver_uart esp_driver_gpio esp_driver_rmt esp_wifi
                                     esp_event esp_netif lwip esp_timer esp_hw_support)
