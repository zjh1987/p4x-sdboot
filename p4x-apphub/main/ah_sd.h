#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

esp_err_t ah_sd_mount(void);
esp_err_t ah_sd_unmount(void);
bool ah_sd_mounted(void);
uint32_t ah_sd_capacity_mb(void);
uint64_t ah_sd_free_bytes(void);
uint64_t ah_sd_total_bytes(void);

/* Translate a user supplied path into an absolute path under /sdcard.
 * Accepts "/sdcard/..." and the holocubic-style "/sd/...".  Rejects ".."
 * components and paths that escape the card.  Returns false on bad input. */
bool ah_path_norm(const char *in, char *out, size_t out_len);
/* Join a normalized base directory and a relative path (no leading slash). */
bool ah_path_join(const char *base, const char *rel, char *out, size_t out_len);

esp_err_t ah_mkdir_p(const char *path);
/* Recursively delete a file or directory. */
esp_err_t ah_rm_rf(const char *path);
/* Read a whole file (NUL terminated). Caller frees.  Returns NULL on error. */
char *ah_file_read(const char *path, size_t *out_len);
/* Write a whole buffer to a file, creating parent directories. */
esp_err_t ah_file_write(const char *path, const void *data, size_t len);
bool ah_file_exists(const char *path);
bool ah_dir_exists(const char *path);
