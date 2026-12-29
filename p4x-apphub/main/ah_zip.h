#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

typedef struct {
    char prefix[160];  /* directory prefix of app.info inside the zip, e.g. "hello/package/" */
    char id_guess[40]; /* best-effort app id derived from the prefix */
    int entries;
    bool has_app_info;
} ah_zip_info_t;

/* Inspect a zip archive: locate app.info and derive an app id. */
esp_err_t ah_zip_probe(const char *zip_path, ah_zip_info_t *info);
/* Extract entries under strip_prefix into dest_dir with the prefix removed.
 * Supports stored (0) and deflate (8) entries; rejects path traversal. */
esp_err_t ah_zip_extract(const char *zip_path, const char *dest_dir,
                         const char *strip_prefix, int *out_files);
