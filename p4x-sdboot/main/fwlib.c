#include "fwlib.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_image_format.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "mbedtls/sha256.h"
#include "soc/lp_system_reg.h"
#include "soc/soc.h"

static const char *TAG = "P4X-FWLIB";

/* Keep the one-shot magic in sync with bootloader_start.c. */
#define P4X_BOOT_REQ_MAGIC 0x50345842u
#define IO_CHUNK 32768u

static bootmgr_fw_t *s_list;
static int s_count;
static bootmgr_installed_t s_installed;

static const char *s_err_names[] = {
    [FW_OK] = "ok",
    [FW_ERR_ARG] = "bad argument",
    [FW_ERR_NO_MEM] = "out of memory",
    [FW_ERR_IO] = "SD I/O error",
    [FW_ERR_NO_PARTITION] = "ota_0 partition missing",
    [FW_ERR_TOO_SMALL] = "file too small",
    [FW_ERR_BAD_MAGIC] = "not an ESP app image",
    [FW_ERR_WRONG_CHIP] = "not an ESP32-P4 image",
    [FW_ERR_NO_HASH] = "image has no appended SHA-256",
    [FW_ERR_BAD_DESC] = "app descriptor missing/invalid",
    [FW_ERR_HASH_MISMATCH] = "SHA-256 does not match",
    [FW_ERR_TOO_LARGE] = "image larger than ota_0",
    [FW_ERR_NOT_INSTALLED] = "no installed app",
    [FW_ERR_BACKUP] = "backup failed",
    [FW_ERR_ERASE] = "flash erase failed",
    [FW_ERR_WRITE] = "flash write failed",
    [FW_ERR_VERIFY] = "image verification failed",
};

const char *fwlib_error_str(fw_err_t err)
{
    if ((unsigned)err < sizeof(s_err_names) / sizeof(s_err_names[0]) &&
        s_err_names[err] != NULL) {
        return s_err_names[err];
    }
    return "unknown error";
}

static const esp_partition_t *ota_partition(void)
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                    ESP_PARTITION_SUBTYPE_APP_OTA_0, "ota_0");
}

static bool copy_field(char *dst, size_t dst_size, const char *src, size_t max)
{
    const void *nul = memchr(src, '\0', max);
    if (nul == NULL || dst_size == 0) {
        return false;
    }
    const size_t len = (size_t)((const char *)nul - src);
    const size_t copy = len < dst_size - 1 ? len : dst_size - 1;
    memcpy(dst, src, copy);
    dst[copy] = '\0';
    return copy > 0;
}

static bool parse_image_header(const uint8_t *buf, size_t len,
                               bootmgr_installed_t *out)
{
    if (len < 512 || buf == NULL || out == NULL) {
        return false;
    }

    esp_image_header_t hdr;
    memcpy(&hdr, buf, sizeof(hdr));
    if (hdr.magic != ESP_IMAGE_HEADER_MAGIC) {
        out->error = FW_ERR_BAD_MAGIC;
        return false;
    }
    if (hdr.chip_id != ESP_CHIP_ID_ESP32P4) {
        out->error = FW_ERR_WRONG_CHIP;
        return false;
    }
    if (!hdr.hash_appended) {
        out->error = FW_ERR_NO_HASH;
        return false;
    }

    esp_app_desc_t desc;
    bool found = false;
    for (size_t off = sizeof(esp_image_header_t);
         off + sizeof(desc) <= len; off += 4) {
        memcpy(&desc.magic_word, buf + off, sizeof(desc.magic_word));
        if (desc.magic_word == ESP_APP_DESC_MAGIC_WORD) {
            memcpy(&desc, buf + off, sizeof(desc));
            found = true;
            break;
        }
    }
    if (!found) {
        out->error = FW_ERR_BAD_DESC;
        return false;
    }
    if (!copy_field(out->project, sizeof(out->project), desc.project_name,
                    sizeof(desc.project_name)) ||
        !copy_field(out->version, sizeof(out->version), desc.version,
                    sizeof(desc.version))) {
        out->error = FW_ERR_BAD_DESC;
        return false;
    }
    out->valid = true;
    return true;
}

static fw_err_t inspect_path(const char *path, bootmgr_fw_t *entry)
{
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        return FW_ERR_IO;
    }
    const esp_partition_t *part = ota_partition();
    if (part == NULL) {
        return FW_ERR_NO_PARTITION;
    }
    if ((uint64_t)st.st_size > part->size) {
        entry->size = (uint32_t)st.st_size;
        return FW_ERR_TOO_LARGE;
    }
    entry->size = (uint32_t)st.st_size;
    if (st.st_size < 512) {
        return FW_ERR_TOO_SMALL;
    }

    uint8_t *buf = malloc(4096);
    if (buf == NULL) {
        return FW_ERR_NO_MEM;
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        free(buf);
        return FW_ERR_IO;
    }
    const size_t want = st.st_size < 4096 ? (size_t)st.st_size : 4096;
    const size_t got = fread(buf, 1, want, f);
    fclose(f);
    if (got != want) {
        free(buf);
        return FW_ERR_IO;
    }

    bootmgr_installed_t info = {0};
    const bool ok = parse_image_header(buf, got, &info);
    free(buf);
    if (!ok) {
        entry->error = info.error;
        return info.error;
    }
    memcpy(entry->project, info.project, sizeof(entry->project));
    memcpy(entry->version, info.version, sizeof(entry->version));
    entry->valid = true;
    entry->error = FW_OK;
    return FW_OK;
}

static int cmp_entry(const void *a, const void *b)
{
    const bootmgr_fw_t *fa = a;
    const bootmgr_fw_t *fb = b;
    if (fa->valid != fb->valid) {
        return fa->valid ? -1 : 1;
    }
    return strcasecmp(fa->file, fb->file);
}

fw_err_t fwlib_rescan(void)
{
    if (s_list == NULL) {
        return FW_ERR_ARG;
    }
    s_count = 0;

    DIR *dir = opendir(FW_DIR);
    if (dir == NULL) {
        ESP_LOGW(TAG, "open %s: errno %d", FW_DIR, errno);
        return FW_ERR_IO;
    }

    struct dirent *de;
    while ((de = readdir(dir)) != NULL && s_count < FW_MAX_ENTRIES) {
        const char *name = de->d_name;
        if (name[0] == '.') {
            continue;
        }
        const size_t len = strlen(name);
        if (len < 5 || len >= FW_FILE_LEN ||
            strcasecmp(name + len - 4, ".bin") != 0) {
            continue;
        }

        char path[300];
        snprintf(path, sizeof(path), "%s/%s", FW_DIR, name);
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
            continue;
        }

        bootmgr_fw_t *e = &s_list[s_count];
        memset(e, 0, sizeof(*e));
        memcpy(e->file, name, len + 1);
        const fw_err_t err = inspect_path(path, e);
        e->valid = (err == FW_OK);
        e->error = err;
        if (!e->valid) {
            ESP_LOGW(TAG, "%s: %s", name, fwlib_error_str(err));
        }
        s_count++;
    }
    closedir(dir);

    if (s_count > 1) {
        qsort(s_list, (size_t)s_count, sizeof(s_list[0]), cmp_entry);
    }
    ESP_LOGI(TAG, "found %d firmware file(s)", s_count);
    return FW_OK;
}

int fwlib_count(void)
{
    return s_count;
}

const bootmgr_fw_t *fwlib_get(int index)
{
    if (index < 0 || index >= s_count || s_list == NULL) {
        return NULL;
    }
    return &s_list[index];
}

const bootmgr_installed_t *fwlib_installed(void)
{
    return &s_installed;
}

static fw_err_t hash_flash(uint32_t offset, uint32_t length, uint8_t out[32])
{
    const esp_partition_t *part = ota_partition();
    if (part == NULL) {
        return FW_ERR_NO_PARTITION;
    }
    uint8_t *buf = malloc(IO_CHUNK);
    if (buf == NULL) {
        return FW_ERR_NO_MEM;
    }

    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    if (mbedtls_sha256_starts(&ctx, 0) != 0) {
        mbedtls_sha256_free(&ctx);
        free(buf);
        return FW_ERR_IO;
    }
    fw_err_t result = FW_OK;
    for (uint32_t off = 0; off < length; off += IO_CHUNK) {
        uint32_t n = length - off;
        if (n > IO_CHUNK) {
            n = IO_CHUNK;
        }
        if (esp_partition_read(part, offset + off, buf, n) != ESP_OK) {
            result = FW_ERR_IO;
            break;
        }
        mbedtls_sha256_update(&ctx, buf, n);
    }
    if (result == FW_OK) {
        mbedtls_sha256_finish(&ctx, out);
    }
    mbedtls_sha256_free(&ctx);
    free(buf);
    return result;
}

fw_err_t fwlib_refresh_installed(void)
{
    const esp_partition_t *part = ota_partition();
    bootmgr_installed_t next = {0};
    fw_err_t err = FW_OK;

    if (part == NULL) {
        err = FW_ERR_NO_PARTITION;
    } else {
        next.partition_size = part->size;
        esp_partition_pos_t pos = {
            .offset = part->address,
            .size = part->size,
        };
        esp_image_metadata_t meta = {0};
        if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &pos, &meta) != ESP_OK) {
            err = FW_ERR_VERIFY;
        } else if (meta.image_len > part->size) {
            err = FW_ERR_VERIFY;
        } else {
            uint8_t *buf = malloc(4096);
            if (buf == NULL) {
                err = FW_ERR_NO_MEM;
            } else if (esp_partition_read(part, 0, buf, 4096) != ESP_OK) {
                free(buf);
                err = FW_ERR_IO;
            } else {
                bootmgr_installed_t info = {0};
                if (!parse_image_header(buf, 4096, &info)) {
                    err = info.error;
                } else {
                    next = info;
                    next.partition_size = part->size;
                    next.size = meta.image_len;
                    err = hash_flash(0, meta.image_len, next.sha256);
                }
                free(buf);
            }
        }
    }

    if (err != FW_OK) {
        next.valid = false;
        next.error = err;
        ESP_LOGW(TAG, "ota_0 has no usable app image: %s", fwlib_error_str(err));
    }
    /*
     * Only publish the new state after all checks complete.  The LVGL task and
     * the console task read this snapshot concurrently; clearing it first made
     * an ordinary "status" during a refresh briefly report "installed: none".
     */
    s_installed = next;
    return err;
}

static fw_err_t verify_file_sha(const char *path, uint32_t expected_size)
{
    if (expected_size < 32) {
        return FW_ERR_TOO_SMALL;
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return FW_ERR_IO;
    }
    uint8_t *buf = malloc(IO_CHUNK);
    if (buf == NULL) {
        fclose(f);
        return FW_ERR_NO_MEM;
    }

    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    uint32_t remaining = expected_size - 32;
    fw_err_t result = FW_OK;
    while (remaining > 0) {
        uint32_t want = remaining > IO_CHUNK ? IO_CHUNK : remaining;
        const size_t got = fread(buf, 1, want, f);
        if (got != want) {
            result = FW_ERR_IO;
            break;
        }
        mbedtls_sha256_update(&ctx, buf, want);
        remaining -= want;
    }
    uint8_t digest[32];
    if (result == FW_OK) {
        mbedtls_sha256_finish(&ctx, digest);
        uint8_t stored[32];
        if (fread(stored, 1, sizeof(stored), f) != sizeof(stored)) {
            result = FW_ERR_IO;
        } else if (memcmp(digest, stored, sizeof(digest)) != 0) {
            result = FW_ERR_HASH_MISMATCH;
        }
    }
    mbedtls_sha256_free(&ctx);
    free(buf);
    fclose(f);
    return result;
}

static fw_err_t hash_file_full(const char *path, uint32_t expected_size,
                               uint8_t out[32])
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return FW_ERR_IO;
    }
    uint8_t *buf = malloc(IO_CHUNK);
    if (buf == NULL) {
        fclose(f);
        return FW_ERR_NO_MEM;
    }
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    fw_err_t result = FW_OK;
    uint32_t remaining = expected_size;
    while (remaining > 0) {
        const uint32_t want = remaining > IO_CHUNK ? IO_CHUNK : remaining;
        if (fread(buf, 1, want, f) != want) {
            result = FW_ERR_IO;
            break;
        }
        mbedtls_sha256_update(&ctx, buf, want);
        remaining -= want;
    }
    if (result == FW_OK) {
        mbedtls_sha256_finish(&ctx, out);
    }
    mbedtls_sha256_free(&ctx);
    free(buf);
    fclose(f);
    return result;
}

static fw_err_t write_file_to_partition(const esp_partition_t *part,
                                        const char *path, uint32_t size,
                                        fw_progress_cb_t progress, void *ctx,
                                        const char *stage)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return FW_ERR_IO;
    }
    uint8_t *buf = malloc(IO_CHUNK);
    if (buf == NULL) {
        fclose(f);
        return FW_ERR_NO_MEM;
    }

    const uint32_t erase_size = (size + 4095u) & ~4095u;
    if (erase_size > part->size) {
        free(buf);
        fclose(f);
        return FW_ERR_TOO_LARGE;
    }
    if (progress != NULL) {
        progress(30, "erase", ctx);
    }
    esp_err_t err = esp_partition_erase_range(part, 0, erase_size);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "erase: %s", esp_err_to_name(err));
        free(buf);
        fclose(f);
        return FW_ERR_ERASE;
    }

    fw_err_t result = FW_OK;
    uint32_t off = 0;
    int last_pct = -1;
    while (off < size) {
        uint32_t want = size - off;
        if (want > IO_CHUNK) {
            want = IO_CHUNK;
        }
        const size_t got = fread(buf, 1, want, f);
        if (got != want) {
            result = FW_ERR_IO;
            break;
        }
        if (esp_partition_write(part, off, buf, want) != ESP_OK) {
            result = FW_ERR_WRITE;
            break;
        }
        off += want;
        if (progress != NULL) {
            const int pct = 35 + (int)((uint64_t)off * 55u / size);
            if (pct != last_pct) {
                progress(pct, stage, ctx);
                last_pct = pct;
            }
        }
    }
    free(buf);
    fclose(f);
    return result;
}

static void sanitize_token(char *dst, size_t dst_size, const char *src)
{
    size_t n = 0;
    for (; src[n] != '\0' && n + 1 < dst_size; n++) {
        const char c = src[n];
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        dst[n] = ok ? c : '_';
    }
    if (n == 0) {
        dst[n++] = 'a';
        dst[n++] = 'p';
        dst[n++] = 'p';
    }
    dst[n] = '\0';
}

fw_err_t fwlib_backup_installed(char *saved_name, size_t saved_name_len)
{
    const esp_partition_t *part = ota_partition();
    if (part == NULL) {
        return FW_ERR_NO_PARTITION;
    }
    if (!s_installed.valid || s_installed.size == 0) {
        const fw_err_t err = fwlib_refresh_installed();
        if (err != FW_OK || !s_installed.valid) {
            return FW_ERR_NOT_INSTALLED;
        }
    }
    if (s_installed.size > part->size) {
        return FW_ERR_VERIFY;
    }

    /*
     * The same image is often already in the SD library under its original
     * filename (for example, p4x-lab-1.0.0.bin).  Compare the full SHA-256 so
     * a switch back does not create a redundant backup-vcube/backup-lab copy.
     */
    for (int i = 0; i < s_count; i++) {
        const bootmgr_fw_t *old = &s_list[i];
        if (!old->valid || old->size != s_installed.size ||
            strcasecmp(old->project, s_installed.project) != 0 ||
            strcasecmp(old->version, s_installed.version) != 0) {
            continue;
        }
        char other_path[300];
        snprintf(other_path, sizeof(other_path), "%s/%s", FW_DIR, old->file);
        uint8_t other_hash[32];
        if (hash_file_full(other_path, old->size, other_hash) == FW_OK &&
            memcmp(other_hash, s_installed.sha256, sizeof(other_hash)) == 0) {
            if (saved_name != NULL && saved_name_len > 0) {
                snprintf(saved_name, saved_name_len, "%s", old->file);
            }
            ESP_LOGI(TAG, "library already has this image: %s", old->file);
            return FW_OK;
        }
    }

    char project[24];
    char version[24];
    sanitize_token(project, sizeof(project), s_installed.project);
    sanitize_token(version, sizeof(version), s_installed.version);
    char name[FW_FILE_LEN];
    snprintf(name, sizeof(name), "backup-%s-%s-%02x%02x%02x%02x.bin",
             project, version, s_installed.sha256[0], s_installed.sha256[1],
             s_installed.sha256[2], s_installed.sha256[3]);
    char path[256];
    snprintf(path, sizeof(path), "%s/%s", FW_DIR, name);

    struct stat st;
    if (stat(path, &st) == 0 && st.st_size == (off_t)s_installed.size) {
        if (saved_name != NULL && saved_name_len > 0) {
            snprintf(saved_name, saved_name_len, "%s", name);
        }
        ESP_LOGI(TAG, "backup already present: %s", name);
        return FW_OK;
    }

    char tmp_path[260];
    if (snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path) >= (int)sizeof(tmp_path)) {
        return FW_ERR_IO;
    }
    FILE *f = fopen(tmp_path, "wb");
    if (f == NULL) {
        return FW_ERR_BACKUP;
    }
    uint8_t *buf = malloc(IO_CHUNK);
    if (buf == NULL) {
        fclose(f);
        remove(tmp_path);
        return FW_ERR_NO_MEM;
    }
    fw_err_t result = FW_OK;
    for (uint32_t off = 0; off < s_installed.size; off += IO_CHUNK) {
        uint32_t n = s_installed.size - off;
        if (n > IO_CHUNK) {
            n = IO_CHUNK;
        }
        if (esp_partition_read(part, off, buf, n) != ESP_OK ||
            fwrite(buf, 1, n, f) != n) {
            result = FW_ERR_BACKUP;
            break;
        }
    }
    free(buf);
    if (fclose(f) != 0 && result == FW_OK) {
        result = FW_ERR_BACKUP;
    }
    if (result != FW_OK) {
        remove(tmp_path);
        return result;
    }

    if (stat(path, &st) == 0) {
        remove(path);
    }
    if (rename(tmp_path, path) != 0) {
        remove(tmp_path);
        return FW_ERR_BACKUP;
    }
    if (saved_name != NULL && saved_name_len > 0) {
        snprintf(saved_name, saved_name_len, "%s", name);
    }
    ESP_LOGI(TAG, "backup saved: %s (%u bytes)", name, (unsigned)s_installed.size);
    return FW_OK;
}

static fw_err_t verify_installed(void)
{
    const esp_partition_t *part = ota_partition();
    if (part == NULL) {
        return FW_ERR_NO_PARTITION;
    }
    esp_partition_pos_t pos = {
        .offset = part->address,
        .size = part->size,
    };
    esp_image_metadata_t meta = {0};
    if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &pos, &meta) != ESP_OK) {
        return FW_ERR_VERIFY;
    }
    return FW_OK;
}

fw_err_t fwlib_install(int index, fw_progress_cb_t progress, void *ctx)
{
    const bootmgr_fw_t *entry = fwlib_get(index);
    const esp_partition_t *part = ota_partition();
    if (entry == NULL || part == NULL) {
        return entry == NULL ? FW_ERR_ARG : FW_ERR_NO_PARTITION;
    }
    if (!entry->valid) {
        return entry->error != FW_OK ? entry->error : FW_ERR_VERIFY;
    }
    if (entry->size > part->size) {
        return FW_ERR_TOO_LARGE;
    }
    if (entry->size < 512) {
        return FW_ERR_TOO_SMALL;
    }

    char path[256];
    snprintf(path, sizeof(path), "%s/%s", FW_DIR, entry->file);
    if (progress != NULL) {
        progress(0, "validate", ctx);
    }
    fw_err_t err = verify_file_sha(path, entry->size);
    if (err != FW_OK) {
        ESP_LOGE(TAG, "pre-check %s: %s", entry->file, fwlib_error_str(err));
        return err;
    }
    bootmgr_fw_t check = {0};
    snprintf(check.file, sizeof(check.file), "%s", entry->file);
    err = inspect_path(path, &check);
    if (err != FW_OK || check.valid == false) {
        return err != FW_OK ? err : FW_ERR_VERIFY;
    }

    fwlib_refresh_installed();
    char backup[FW_FILE_LEN] = {0};
    const bool had_installed = s_installed.valid;
    if (had_installed) {
        if (progress != NULL) {
            progress(3, "backup", ctx);
        }
        err = fwlib_backup_installed(backup, sizeof(backup));
        if (err != FW_OK) {
            ESP_LOGE(TAG, "current app backup failed: %s", fwlib_error_str(err));
            return FW_ERR_BACKUP;
        }
    }

    err = write_file_to_partition(part, path, check.size, progress, ctx, "write");
    if (err != FW_OK) {
        return err;
    }

    if (progress != NULL) {
        progress(93, "verify", ctx);
    }
    err = verify_installed();
    if (err != FW_OK) {
        ESP_LOGE(TAG, "new image did not verify; restoring previous image");
        if (had_installed) {
            char backup_path[256];
            snprintf(backup_path, sizeof(backup_path), "%s/%s", FW_DIR, backup);
            fw_err_t restore = verify_file_sha(backup_path, s_installed.size);
            if (restore == FW_OK) {
                restore = write_file_to_partition(part, backup_path,
                                                  s_installed.size, NULL, NULL,
                                                  "restore");
            }
            if (restore == FW_OK) {
                ESP_LOGW(TAG, "previous image restored from %s", backup);
            } else {
                ESP_LOGE(TAG, "restore failed: %s", fwlib_error_str(restore));
            }
        }
        fwlib_refresh_installed();
        return FW_ERR_VERIFY;
    }

    err = fwlib_refresh_installed();
    if (err != FW_OK || !s_installed.valid) {
        return FW_ERR_VERIFY;
    }
    if (progress != NULL) {
        progress(100, "done", ctx);
    }
    ESP_LOGI(TAG, "installed %s %s (%u bytes) into ota_0",
             s_installed.project, s_installed.version, (unsigned)s_installed.size);
    return FW_OK;
}

fw_err_t fwlib_boot_installed(void)
{
    if (!s_installed.valid) {
        const fw_err_t err = fwlib_refresh_installed();
        if (err != FW_OK || !s_installed.valid) {
            return FW_ERR_NOT_INSTALLED;
        }
    }
    if (verify_installed() != FW_OK) {
        return FW_ERR_VERIFY;
    }
    ESP_LOGI(TAG, "one-shot boot request: %s %s", s_installed.project,
             s_installed.version);
    REG_WRITE(LP_SYSTEM_REG_LP_STORE0_REG, P4X_BOOT_REQ_MAGIC);
    esp_restart();
    return FW_ERR_IO; /* not reached */
}

void fwlib_clear_boot_request(void)
{
    if (REG_READ(LP_SYSTEM_REG_LP_STORE0_REG) == P4X_BOOT_REQ_MAGIC) {
        REG_WRITE(LP_SYSTEM_REG_LP_STORE0_REG, 0);
    }
}

void fwlib_reboot_to_menu(void)
{
    fwlib_clear_boot_request();
    esp_restart();
}

fw_err_t fwlib_init(void)
{
    if (s_list == NULL) {
        s_list = calloc(FW_MAX_ENTRIES, sizeof(s_list[0]));
        if (s_list == NULL) {
            return FW_ERR_NO_MEM;
        }
    }
    s_count = 0;
    fwlib_clear_boot_request();
    (void)fwlib_refresh_installed();
    return FW_OK;
}
