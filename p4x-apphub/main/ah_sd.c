#include "ah_sd.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ah_config.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "m5_corep4x/bsp.h"
#include "sdmmc_cmd.h"

static const char *TAG = "AH-SD";

#define SD_HOST SPI3_HOST
#define SD_KHZ 40000

static sdmmc_card_t *s_card;
static bool s_bus;

bool ah_sd_mounted(void) { return s_card != NULL; }

uint64_t ah_sd_total_bytes(void)
{
    if (s_card == NULL) {
        return 0;
    }
    return (uint64_t)s_card->csd.capacity * 512ULL;
}

uint32_t ah_sd_capacity_mb(void)
{
    return (uint32_t)(ah_sd_total_bytes() / (1024ULL * 1024ULL));
}

uint64_t ah_sd_free_bytes(void)
{
    if (s_card == NULL) {
        return 0;
    }
    uint64_t total = 0, free_b = 0;
    if (esp_vfs_fat_info(AH_SD_MOUNT, &total, &free_b) != ESP_OK) {
        return 0;
    }
    return free_b;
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

esp_err_t ah_sd_mount(void)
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
        .format_if_mount_failed = false,
        .max_files = 12,
        .allocation_unit_size = 64 * 1024,
    };
    err = esp_vfs_fat_sdspi_mount(AH_SD_MOUNT, &host, &slot, &mount, &s_card);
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
    ESP_LOGI(TAG, "card %s, %u MB", s_card->cid.name,
             (unsigned)ah_sd_capacity_mb());
    return ESP_OK;
}

esp_err_t ah_sd_unmount(void)
{
    if (s_card == NULL) {
        return ESP_OK;
    }
    esp_err_t err = esp_vfs_fat_sdcard_unmount(AH_SD_MOUNT, s_card);
    s_card = NULL;
    if (s_bus) {
        spi_bus_free(SD_HOST);
        s_bus = false;
    }
    return err;
}

/* ------------------------------------------------------------- paths */

static bool path_has_dotdot(const char *p)
{
    const char *s = p;
    while (*s) {
        while (*s == '/') {
            s++;
        }
        const char *start = s;
        while (*s && *s != '/') {
            s++;
        }
        size_t n = (size_t)(s - start);
        if (n == 2 && start[0] == '.' && start[1] == '.') {
            return true;
        }
    }
    return false;
}

bool ah_path_norm(const char *in, char *out, size_t out_len)
{
    if (in == NULL || out == NULL || out_len < 16) {
        return false;
    }
    if (path_has_dotdot(in)) {
        return false;
    }
    char tmp[320];
    size_t len = strlen(in);
    if (in[0] != '/') {
        /* Relative paths are interpreted from the card root. */
        if (len + 2 > sizeof(tmp)) {
            return false;
        }
        tmp[0] = '/';
        memcpy(tmp + 1, in, len + 1);
    } else {
        if (len + 1 > sizeof(tmp)) {
            return false;
        }
        memcpy(tmp, in, len + 1);
    }
    /* Map /sd or /sd/... to /sdcard... (holocubic compatibility). */
    if (strcmp(tmp, "/sd") == 0) {
        size_t mlen = strlen(AH_SD_MOUNT);
        if (mlen + 1 > sizeof(tmp)) {
            return false;
        }
        memcpy(tmp, AH_SD_MOUNT, mlen + 1);
    } else if (strncmp(tmp, "/sd/", 4) == 0) {
        const char *rest = tmp + 3; /* starts with '/' */
        size_t rlen = strlen(rest);
        size_t mlen = strlen(AH_SD_MOUNT);
        if (mlen + rlen + 1 > sizeof(tmp)) {
            return false;
        }
        memmove(tmp + mlen, rest, rlen + 1);
        memcpy(tmp, AH_SD_MOUNT, mlen);
    }
    if (strcmp(tmp, AH_SD_MOUNT) != 0 &&
        strncmp(tmp, AH_SD_MOUNT "/", strlen(AH_SD_MOUNT) + 1) != 0) {
        return false;
    }
    size_t tlen = strlen(tmp);
    if (tlen >= out_len) {
        return false;
    }
    memcpy(out, tmp, tlen + 1);
    /* Strip trailing slash (except for the mount point itself). */
    while (tlen > strlen(AH_SD_MOUNT) && out[tlen - 1] == '/') {
        out[--tlen] = '\0';
    }
    return true;
}

bool ah_path_join(const char *base, const char *rel, char *out, size_t out_len)
{
    if (rel == NULL || rel[0] == '\0') {
        return false;
    }
    if (rel[0] == '/') {
        return false; /* rel must be relative */
    }
    char tmp[360];
    int n = snprintf(tmp, sizeof(tmp), "%s/%s", base, rel);
    if (n <= 0 || (size_t)n >= sizeof(tmp)) {
        return false;
    }
    return ah_path_norm(tmp, out, out_len);
}

/* ------------------------------------------------------------- fs helpers */

esp_err_t ah_mkdir_p(const char *path)
{
    char tmp[300];
    snprintf(tmp, sizeof(tmp), "%s", path);
    size_t len = strlen(tmp);
    while (len > 1 && tmp[len - 1] == '/') {
        tmp[--len] = '\0';
    }
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0777);
            *p = '/';
        }
    }
    if (mkdir(tmp, 0777) != 0 && errno != EEXIST) {
        return ESP_FAIL;
    }
    return ESP_OK;
}

bool ah_file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && !S_ISDIR(st.st_mode);
}

bool ah_dir_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

esp_err_t ah_rm_rf(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0) {
        return ESP_ERR_NOT_FOUND;
    }
    if (!S_ISDIR(st.st_mode)) {
        return remove(path) == 0 ? ESP_OK : ESP_FAIL;
    }
    DIR *d = opendir(path);
    if (d == NULL) {
        return ESP_FAIL;
    }
    struct dirent *de;
    esp_err_t err = ESP_OK;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }
        char child[420];
        int n = snprintf(child, sizeof(child), "%s/%s", path, de->d_name);
        if (n <= 0 || (size_t)n >= sizeof(child)) {
            continue;
        }
        if (ah_rm_rf(child) != ESP_OK) {
            err = ESP_FAIL;
        }
    }
    closedir(d);
    if (rmdir(path) != 0) {
        err = ESP_FAIL;
    }
    return err;
}

char *ah_file_read(const char *path, size_t *out_len)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long size = ftell(f);
    if (size < 0 || size > 8 * 1024 * 1024) {
        fclose(f);
        return NULL;
    }
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)size + 1);
    if (buf == NULL) {
        fclose(f);
        return NULL;
    }
    size_t got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    buf[got] = '\0';
    if (out_len != NULL) {
        *out_len = got;
    }
    return buf;
}

esp_err_t ah_file_write(const char *path, const void *data, size_t len)
{
    char dir[300];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash != NULL && slash != dir) {
        *slash = '\0';
        ah_mkdir_p(dir);
    }
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        return ESP_FAIL;
    }
    size_t wrote = (len > 0) ? fwrite(data, 1, len, f) : 0;
    fclose(f);
    return (wrote == len) ? ESP_OK : ESP_FAIL;
}
