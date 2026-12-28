#include "bootmgr_sd.h"

#include <stdio.h>

#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "m5_corep4x/bsp.h"
#include "sdmmc_cmd.h"

static const char *TAG = "P4X-SD";

#define SD_HOST SPI3_HOST
#define SD_KHZ 40000
#define SD_MOUNT_POINT "/sdcard"

static sdmmc_card_t *s_card;
static bool s_bus;

bool bootmgr_sd_mounted(void)
{
    return s_card != NULL;
}

uint32_t bootmgr_sd_capacity_mb(void)
{
    if (s_card == NULL) {
        return 0;
    }
    return (uint32_t)((uint64_t)s_card->csd.capacity * 512ULL /
                      (1024ULL * 1024ULL));
}

static esp_err_t bus_up(void)
{
    if (s_bus) {
        return ESP_OK;
    }
    m5_corep4x_set_switch(M5_COREP4X_SWITCH_L3B, true);
    vTaskDelay(pdMS_TO_TICKS(20));

    const spi_bus_config_t bus = {
        .mosi_io_num = M5_COREP4X_SD_MOSI,
        .miso_io_num = M5_COREP4X_SD_MISO,
        .sclk_io_num = M5_COREP4X_SD_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4096,
    };
    esp_err_t err = spi_bus_initialize(SD_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "spi bus: %s", esp_err_to_name(err));
        return err;
    }
    s_bus = true;
    return ESP_OK;
}

esp_err_t bootmgr_sd_mount(void)
{
    if (s_card != NULL) {
        return ESP_OK;
    }

    bool inserted = false;
    if (m5_corep4x_sd_detected(&inserted) != ESP_OK || !inserted) {
        return ESP_ERR_NOT_FOUND;
    }
    esp_err_t err = bus_up();
    if (err != ESP_OK) {
        return err;
    }

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SD_HOST;
    host.max_freq_khz = SD_KHZ;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs = M5_COREP4X_SD_CS;
    slot.host_id = SD_HOST;
    const esp_vfs_fat_mount_config_t mount = {
        .format_if_mount_failed = false, /* never erase a card in the menu */
        .max_files = 8,
        .allocation_unit_size = 64 * 1024,
    };

    err = esp_vfs_fat_sdspi_mount(SD_MOUNT_POINT, &host, &slot, &mount, &s_card);
    if (err != ESP_OK) {
        s_card = NULL;
        if (s_bus) {
            spi_bus_free(SD_HOST);
            s_bus = false;
        }
        ESP_LOGW(TAG, "mount: %s", esp_err_to_name(err));
        return err;
    }

    const sdspi_dev_handle_t handle = (sdspi_dev_handle_t)s_card->host.slot;
    (void)sdspi_host_set_card_clk(handle, SD_KHZ);
    int real = 0;
    sdspi_host_get_real_freq(handle, &real);
    ESP_LOGI(TAG, "card %s, %u MB, SD clock %d kHz", s_card->cid.name,
             (unsigned)bootmgr_sd_capacity_mb(), real);
    return ESP_OK;
}

esp_err_t bootmgr_sd_unmount(void)
{
    if (s_card == NULL) {
        return ESP_OK;
    }
    esp_err_t err = esp_vfs_fat_sdcard_unmount(SD_MOUNT_POINT, s_card);
    s_card = NULL;
    if (s_bus) {
        spi_bus_free(SD_HOST);
        s_bus = false;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "unmount: %s", esp_err_to_name(err));
    }
    return err;
}

esp_err_t bootmgr_sd_refresh(void)
{
    if (s_card != NULL) {
        bool inserted = false;
        if (m5_corep4x_sd_detected(&inserted) == ESP_OK && !inserted) {
            (void)bootmgr_sd_unmount();
            return ESP_ERR_NOT_FOUND;
        }
        return ESP_OK;
    }
    return bootmgr_sd_mount();
}
