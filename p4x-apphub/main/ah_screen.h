#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/* Capture the active LVGL screen as a 24-bit BMP.  The caller frees *out_buf
 * with free().  Safe to call from any task (takes the LVGL port lock). */
esp_err_t ah_screen_capture_bmp(uint8_t **out_buf, size_t *out_len);
