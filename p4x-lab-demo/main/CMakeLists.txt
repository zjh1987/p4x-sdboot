idf_component_register(
    SRCS
        "lab_main.c"
        "fonts/p4x_lab_font_18.c"
        "fonts/p4x_lab_font_24.c"
    INCLUDE_DIRS "."
    REQUIRES
        m5_bsp_corep4x
        esp_lcd
        esp_lcd_touch
        esp_app_format
        esp_timer
        esp_lvgl_port
        lvgl
        freertos
        log
)
