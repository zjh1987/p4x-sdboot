#pragma once

#include <stdbool.h>

#include "esp_lcd_touch.h"
#include "m5_corep4x/bsp.h"

/* Start LVGL, the touch poller and the home screen. */
void bootmgr_ui_start(const m5_corep4x_display_t *display,
                      esp_lcd_touch_handle_t touch);

/* Queue jobs. Return false if another job is active or inputs are invalid. */
bool bootmgr_ui_start_install(int index);
bool bootmgr_ui_start_backup(void);

/* True while an install/backup task owns the UI. */
bool bootmgr_ui_busy(void);

/* Re-read the card and firmware list, then refresh the visible page. */
void bootmgr_ui_refresh(void);

/* Debug/automation: inject one short tap in logical 480x480 coordinates. */
void bootmgr_ui_inject_tap(int x, int y);
