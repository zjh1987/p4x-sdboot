/*
 * Minimal second-stage bootloader for the P4X SD Boot Manager.
 *
 * A request written to an RTC/LP store register makes it boot ota_0 once.
 * The request is cleared before the image is loaded, so the next reset always
 * returns to the factory boot manager.  This lets the installed application be
 * any normal ESP-IDF binary; no modification of that application is needed.
 *
 * Based on the ESP-IDF custom bootloader API (Apache-2.0).
 */
#include <stdbool.h>
#include <stdint.h>
#include <sys/reent.h>

#include "sdkconfig.h"
#include "esp_log.h"
#include "bootloader_init.h"
#include "bootloader_utility.h"
#include "bootloader_common.h"
#include "esp_flash_partitions.h"
#include "soc/soc.h"
#include "soc/lp_system_reg.h"

#define P4X_BOOT_REQ_MAGIC 0x50345842u /* "P4XB" */

static const char *TAG = "p4xboot";

void __attribute__((noreturn)) call_start_cpu0(void)
{
    bootloader_state_t bs = {0};

    if (bootloader_init() != ESP_OK) {
        bootloader_reset();
    }

    if (!bootloader_utility_load_partition_table(&bs)) {
        ESP_LOGE(TAG, "partition table invalid");
        bootloader_reset();
    }

    int index = FACTORY_INDEX;
    if (REG_READ(LP_SYSTEM_REG_LP_STORE0_REG) == P4X_BOOT_REQ_MAGIC) {
        /* One-shot hand-off: clear first, even if ota_0 turns out invalid. */
        REG_WRITE(LP_SYSTEM_REG_LP_STORE0_REG, 0);
        if (bs.app_count > 0 && bs.ota[0].offset != 0) {
            ESP_LOGI(TAG, "P4X one-shot request -> ota_0");
            index = 0;
        } else {
            ESP_LOGW(TAG, "P4X request ignored: ota_0 missing");
        }
    } else {
        ESP_LOGI(TAG, "P4X boot menu (factory)");
    }

    /* load_boot_image verifies the image and falls back to factory if invalid. */
    bootloader_utility_load_boot_image(&bs, index);
}

#if CONFIG_LIBC_NEWLIB
struct _reent *__getreent(void)
{
    return _GLOBAL_REENT;
}
#endif
