idf_component_register(SRCS "ui_theme.c" "ui_home.c" "ui_detail.c"
                             "fonts/ui_font_vn_12.c"
                             "fonts/ui_font_vn_14.c"
                             "fonts/ui_font_vn_16.c"
                             "fonts/ui_font_vn_20.c"
                       INCLUDE_DIRS "include"
                       REQUIRES lvgl hmi_model hmi_proto bsp_lcd
                       PRIV_REQUIRES freertos)
