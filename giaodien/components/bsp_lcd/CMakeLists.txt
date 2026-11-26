idf_component_register(SRCS "bsp_lcd.c" "bsp_touch.c"
                       INCLUDE_DIRS "include"
                       REQUIRES board_config lvgl
                       PRIV_REQUIRES esp_lcd esp_driver_gpio esp_driver_spi
                                     esp_driver_ledc esp_timer log nvs_flash
                                     esp_lvgl_port esp_lcd_ili9341)
