#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_lcd_touch.h"
#include "m5_corep4x/bsp.h"

void ah_ui_start(const m5_corep4x_display_t *display, esp_lcd_touch_handle_t touch);
/* Rebuild the app grid and status labels (takes the LVGL lock). */
void ah_ui_refresh(void);
/* Poll network/SD state from the main loop and update labels when changed. */
void ah_ui_poll(void);
/* Switch the display to a fresh app screen with the home overlay button. */
void ah_ui_app_begin(const char *app_name);
/* Tear down the app screen and return to the launcher. */
void ah_ui_app_end(void);
void ah_ui_set_error(const char *msg);
void ah_ui_set_brightness(uint8_t percent);
uint8_t ah_ui_get_brightness(void);
