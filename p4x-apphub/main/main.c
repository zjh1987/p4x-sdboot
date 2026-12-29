#include <sys/stat.h>

#include "ah_apps.h"
#include "ah_config.h"
#include "ah_http.h"
#include "ah_log.h"
#include "ah_lua.h"
#include "ah_net.h"
#include "ah_sd.h"
#include "ah_ui.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "m5_corep4x/bsp.h"

static const char *TAG = "P4X-APP";

void app_main(void)
{
    ESP_LOGI(TAG, "%s %s", AH_NAME, AH_VERSION);
    ah_log_init();
    ah_log_printf('I', "%s %s booting", AH_NAME, AH_VERSION);

    /* Full power sequence (USB-A/USB-C 5 V cycles) so the Ethernet PHY and
     * the SD rail come up cleanly on a cold boot from the boot manager. */
    m5_corep4x_set_fast_boot(false);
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

    if (ah_sd_mount() == ESP_OK) {
        (void)mkdir(AH_APPS_DIR, 0777);
        (void)mkdir(AH_UPLOAD_DIR, 0777);
    } else {
        ESP_LOGW(TAG, "SD card not mounted at startup");
        ah_log_printf('W', "SD card not mounted - insert a FAT32 card");
    }

    ah_apps_init();
    ah_apps_ensure_devrun();
    if (ah_sd_mounted()) {
        (void)ah_apps_scan();
    }

    ah_ui_start(&display, touch);
    ah_lua_init();

    esp_err_t nerr = esp_netif_init();
    if (nerr != ESP_OK && nerr != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "esp_netif_init: %s", esp_err_to_name(nerr));
    }
    nerr = esp_event_loop_create_default();
    if (nerr != ESP_OK && nerr != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "event loop: %s", esp_err_to_name(nerr));
    }
    if (ah_net_start() != ESP_OK) {
        ah_log_printf('E', "ethernet start failed");
    }
    if (ah_http_start() != ESP_OK) {
        ah_log_printf('E', "HTTP server start failed");
    }
    m5_corep4x_backlight_set(80);

    /* Main loop: refresh the launcher status (IP, SD, app count) and retry
     * mounting the SD card if it was missing at boot. */
    int sd_retry = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));
        ah_ui_poll();
        if (!ah_sd_mounted()) {
            if (++sd_retry >= 8) {
                sd_retry = 0;
                if (ah_sd_mount() == ESP_OK) {
                    (void)mkdir(AH_APPS_DIR, 0777);
                    (void)mkdir(AH_UPLOAD_DIR, 0777);
                    ah_apps_ensure_devrun();
                    ah_apps_scan();
                    ah_ui_refresh();
                    ah_log_printf('I', "SD card mounted");
                }
            }
        } else {
            sd_retry = 0;
        }
    }
}
