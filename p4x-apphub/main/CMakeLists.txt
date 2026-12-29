idf_component_register(
    SRCS
        "main.c"
        "ah_log.c"
        "ah_sd.c"
        "ah_net.c"
        "ah_apps.c"
        "ah_zip.c"
        "ah_lua.c"
        "ah_lua_libs.c"
        "ah_lua_lvgl.c"
        "ah_ui.c"
        "ah_http.c"
        "ah_screen.c"
        "fonts/p4x_font_cn_16.c"
        "fonts/p4x_font_cn_18.c"
        "fonts/p4x_font_cn_24.c"
    INCLUDE_DIRS "."
    REQUIRES
        m5_bsp_corep4x
        lua
        esp_lcd
        esp_lcd_touch
        esp_driver_sdspi
        esp_driver_spi
        fatfs
        sdmmc
        esp_partition
        esp_app_format
        esp_system
        esp_hw_support
        esp_timer
        nvs_flash
        mbedtls
        esp_driver_usb_serial_jtag
        esp_lvgl_port
        lvgl
        freertos
        log
        esp_eth
        esp_netif
        esp_event
        lwip
        esp_http_server
        esp_http_client
        json
        esp_driver_gpio
        esp_driver_i2c
        esp_rom
)

# Web IDE assets are embedded into the firmware image.
target_add_binary_data(${COMPONENT_LIB} "../web/index.html" TEXT)
target_add_binary_data(${COMPONENT_LIB} "../web/app.js" TEXT)
target_add_binary_data(${COMPONENT_LIB} "../web/style.css" TEXT)
