#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FW_DIR "/sdcard/firmware"
#define FW_MAX_ENTRIES 64
#define FW_FILE_LEN 128
#define FW_FIELD_LEN 33

typedef enum {
    FW_OK = 0,
    FW_ERR_ARG,
    FW_ERR_NO_MEM,
    FW_ERR_IO,
    FW_ERR_NO_PARTITION,
    FW_ERR_TOO_SMALL,
    FW_ERR_BAD_MAGIC,
    FW_ERR_WRONG_CHIP,
    FW_ERR_NO_HASH,
    FW_ERR_BAD_DESC,
    FW_ERR_HASH_MISMATCH,
    FW_ERR_TOO_LARGE,
    FW_ERR_NOT_INSTALLED,
    FW_ERR_BACKUP,
    FW_ERR_ERASE,
    FW_ERR_WRITE,
    FW_ERR_VERIFY,
} fw_err_t;

typedef struct {
    char file[FW_FILE_LEN];
    char project[FW_FIELD_LEN];
    char version[FW_FIELD_LEN];
    uint32_t size;
    bool valid;
    fw_err_t error;
} bootmgr_fw_t;

typedef struct {
    bool valid;
    fw_err_t error;
    char project[FW_FIELD_LEN];
    char version[FW_FIELD_LEN];
    uint32_t size;
    uint32_t partition_size;
    uint8_t sha256[32];
} bootmgr_installed_t;

typedef void (*fw_progress_cb_t)(int percent, const char *stage, void *ctx);

const char *fwlib_error_str(fw_err_t err);

/* Call once after the partition table is available. */
fw_err_t fwlib_init(void);

/* Rescan FW_DIR. Does not modify the card. */
fw_err_t fwlib_rescan(void);
int fwlib_count(void);
const bootmgr_fw_t *fwlib_get(int index);

const bootmgr_installed_t *fwlib_installed(void);
fw_err_t fwlib_refresh_installed(void);

/*
 * Validate and install firmware[index] into ota_0.  Before erasing ota_0 the
 * currently installed image is saved to the SD card.  The new image is
 * verified again after writing; a failed verification restores the backup.
 */
fw_err_t fwlib_install(int index, fw_progress_cb_t progress, void *ctx);

/* Save the installed image under FW_DIR; returns its basename if requested. */
fw_err_t fwlib_backup_installed(char *saved_name, size_t saved_name_len);

/* One-shot RTC hand-off followed by a reset into ota_0. */
fw_err_t fwlib_boot_installed(void);

/* Clear any stale one-shot request. */
void fwlib_clear_boot_request(void);

/* Reboot without a request, returning to this factory boot manager. */
void fwlib_reboot_to_menu(void);
