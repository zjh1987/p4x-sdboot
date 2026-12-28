# M5Stack CoreP4X board support, trimmed to what V-Cube! v1.0 uses:
# board power, MIPI-DSI display + backlight, CST3530 touch.
#
# Taken from m5stack/M5CoreP4X-UserDemo via the m5stack-firmware repository
# (platforms/esp-idf/m5_bsp_corep4x). Files keep their original copyright and
# SPDX headers. Local change: ported to ESP-IDF 5.5.4 (the upstream component
# targets IDF >= 6.0) - the DPI panel config names `pixel_format` and the
# refresh callback is `on_refresh_done` here.
idf_component_register(
    SRCS
        "src/board.c"
        "src/cst3530.c"
        "src/display.c"
        "src/ioe1.c"
        "src/pm1.c"
        "src/power.c"
        "src/st7102.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "src"
    REQUIRES esp_driver_gpio esp_driver_i2c esp_lcd
    PRIV_REQUIRES esp_hw_support esp_system esp_timer hal log
    REQUIRED_IDF_TARGETS esp32p4
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
