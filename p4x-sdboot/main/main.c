#include <sys/stat.h>

#include "bootmgr_console.h"
#include "bootmgr_sd.h"
#include "bootmgr_ui.h"
#include "esp_log.h"
#include "fwlib.h"
#include "m5_corep4x/bsp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "P4X-BOOT";

void app_main(void)
{
    ESP_LOGI(TAG, "P4X SD Boot Manager 1.0.0");
    fwlib_clear_boot_request();

    m5_corep4x_set_fast_boot(true);
    m5_corep4x_display_t display = {0};
    esp_err_t err = m5_corep4x_display_new(3, &display);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "display init: %s", esp_err_to_name(err));
    }
    m5_corep4x_backlight_set(0);

    esp_lcd_touch_handle_t touch = NULL;
    err = m5_corep4x_touch_new(&touch);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "touch init: %s", esp_err_to_name(err));
    }

    err = bootmgr_sd_mount();
    if (err == ESP_OK) {
        (void)mkdir(FW_DIR, 0777);
    } else {
        ESP_LOGW(TAG, "SD not mounted at startup: %s", esp_err_to_name(err));
    }

    if (fwlib_init() != FW_OK) {
        ESP_LOGE(TAG, "firmware library allocation failed");
    }
    if (bootmgr_sd_mounted()) {
        (void)fwlib_rescan();
    }

    if (display.panel != NULL) {
        bootmgr_ui_start(&display, touch);
    } else {
        ESP_LOGE(TAG, "no display; serial console only");
    }
    bootmgr_console_start();
    m5_corep4x_backlight_set(80);

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
