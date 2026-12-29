#include "ah_zip.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "ah_sd.h"
#include "esp_log.h"
#include "miniz.h"

static const char *TAG = "AH-ZIP";

#define ZIP_EOCD_SIG 0x06054b50u
#define ZIP_CD_SIG 0x02014b50u
#define ZIP_LOCAL_SIG 0x04034b50u
#define ZIP_MAX_ENTRIES 1024
#define ZIP_MAX_CD (1024 * 1024)
#define ZIP_MAX_ENTRY_OUT (16 * 1024 * 1024)
#define ZIP_MAX_TOTAL_OUT (64 * 1024 * 1024)

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

typedef struct {
    FILE *f;
    long file_size;
    uint32_t cd_offset;
    uint32_t cd_size;
    uint16_t entries;
    uint8_t *cd;
} zip_t;

static void zip_close(zip_t *z)
{
    if (z->cd != NULL) {
        free(z->cd);
        z->cd = NULL;
    }
    if (z->f != NULL) {
        fclose(z->f);
        z->f = NULL;
    }
}

static esp_err_t zip_open(zip_t *z, const char *path)
{
    memset(z, 0, sizeof(*z));
    z->f = fopen(path, "rb");
    if (z->f == NULL) {
        return ESP_ERR_NOT_FOUND;
    }
    if (fseek(z->f, 0, SEEK_END) != 0) {
        zip_close(z);
        return ESP_FAIL;
    }
    z->file_size = ftell(z->f);
    if (z->file_size < 22) {
        zip_close(z);
        return ESP_ERR_INVALID_ARG;
    }
    long tail_len = z->file_size < 65557 ? z->file_size : 65557;
    long tail_off = z->file_size - tail_len;
    uint8_t *tail = malloc((size_t)tail_len);
    if (tail == NULL) {
        zip_close(z);
        return ESP_ERR_NO_MEM;
    }
    if (fseek(z->f, tail_off, SEEK_SET) != 0 ||
        fread(tail, 1, (size_t)tail_len, z->f) != (size_t)tail_len) {
        free(tail);
        zip_close(z);
        return ESP_FAIL;
    }
    long eocd = -1;
    for (long i = tail_len - 22; i >= 0; i--) {
        if (rd32(tail + i) == ZIP_EOCD_SIG) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0) {
        free(tail);
        zip_close(z);
        return ESP_ERR_INVALID_ARG;
    }
    z->entries = rd16(tail + eocd + 10);
    z->cd_size = rd32(tail + eocd + 12);
    z->cd_offset = rd32(tail + eocd + 16);
    free(tail);
    if (z->entries == 0 || z->entries > ZIP_MAX_ENTRIES ||
        z->cd_size == 0 || z->cd_size > ZIP_MAX_CD ||
        (long)z->cd_offset + (long)z->cd_size > z->file_size) {
        zip_close(z);
        return ESP_ERR_INVALID_ARG;
    }
    z->cd = malloc(z->cd_size);
    if (z->cd == NULL) {
        zip_close(z);
        return ESP_ERR_NO_MEM;
    }
    if (fseek(z->f, (long)z->cd_offset, SEEK_SET) != 0 ||
        fread(z->cd, 1, z->cd_size, z->f) != z->cd_size) {
        zip_close(z);
        return ESP_FAIL;
    }
    return ESP_OK;
}

typedef struct {
    char name[300];
    uint16_t method;
    uint32_t csize;
    uint32_t usize;
    uint32_t local_off;
} zip_entry_t;

static bool cd_next(const zip_t *z, uint32_t *pos, zip_entry_t *out)
{
    if (*pos + 46 > z->cd_size) {
        return false;
    }
    const uint8_t *p = z->cd + *pos;
    if (rd32(p) != ZIP_CD_SIG) {
        return false;
    }
    uint16_t nlen = rd16(p + 28);
    uint16_t elen = rd16(p + 30);
    uint16_t clen = rd16(p + 32);
    if (*pos + 46 + nlen + elen + clen > z->cd_size) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->method = rd16(p + 10);
    out->csize = rd32(p + 20);
    out->usize = rd32(p + 24);
    out->local_off = rd32(p + 42);
    size_t n = nlen < sizeof(out->name) - 1 ? nlen : sizeof(out->name) - 1;
    memcpy(out->name, p + 46, n);
    out->name[n] = '\0';
    /* Normalise backslashes (some Windows zippers). */
    for (size_t i = 0; i < n; i++) {
        if (out->name[i] == '\\') {
            out->name[i] = '/';
        }
    }
    *pos += 46 + nlen + elen + clen;
    return true;
}

static bool is_valid_id_chars(const char *s)
{
    if (s == NULL || s[0] == '\0' || s[0] == '.' || s[0] == '-') {
        return false;
    }
    for (const char *p = s; *p; p++) {
        if (!(isalnum((unsigned char)*p) || *p == '_' || *p == '-')) {
            return false;
        }
    }
    return true;
}

esp_err_t ah_zip_probe(const char *zip_path, ah_zip_info_t *info)
{
    memset(info, 0, sizeof(*info));
    zip_t z;
    esp_err_t err = zip_open(&z, zip_path);
    if (err != ESP_OK) {
        return err;
    }
    uint32_t pos = 0;
    zip_entry_t e;
    while (cd_next(&z, &pos, &e)) {
        info->entries++;
        if (!info->has_app_info) {
            size_t n = strlen(e.name);
            const char *suffix = "app.info";
            size_t sl = strlen(suffix);
            if (n >= sl && strcasecmp(e.name + n - sl, suffix) == 0) {
                /* Prefix is everything up to and including the last '/'. */
                char *slash = strrchr(e.name, '/');
                size_t plen = slash ? (size_t)(slash - e.name + 1) : 0;
                if (plen >= sizeof(info->prefix)) {
                    plen = sizeof(info->prefix) - 1;
                }
                memcpy(info->prefix, e.name, plen);
                info->prefix[plen] = '\0';
                info->has_app_info = true;

                /* Guess an id: "<id>/package/" -> "<id>", "<id>/" -> "<id>". */
                char tmp[200];
                memcpy(tmp, info->prefix, plen + 1);
                size_t l = strlen(tmp);
                while (l > 0 && tmp[l - 1] == '/') {
                    tmp[--l] = '\0';
                }
                char *last = strrchr(tmp, '/');
                char *leaf = last ? last + 1 : tmp;
                if (strcasecmp(leaf, "package") == 0) {
                    if (last != NULL) {
                        *last = '\0';
                        char *prev = strrchr(tmp, '/');
                        leaf = prev ? prev + 1 : tmp;
                    }
                }
                if (is_valid_id_chars(leaf)) {
                    size_t ll = strlen(leaf);
                    if (ll >= sizeof(info->id_guess)) {
                        ll = sizeof(info->id_guess) - 1;
                    }
                    memcpy(info->id_guess, leaf, ll);
                    info->id_guess[ll] = '\0';
                }
            }
        }
    }
    zip_close(&z);
    return info->entries > 0 ? ESP_OK : ESP_ERR_INVALID_ARG;
}

/* Strip a leading prefix from an entry name; returns NULL when the entry is
 * outside the prefix or unsafe. */
static const char *strip_entry(const char *name, const char *prefix)
{
    if (strcasecmp(name, "__MACOSX") == 0) {
        return NULL;
    }
    size_t plen = strlen(prefix);
    if (plen > 0) {
        if (strncmp(name, prefix, plen) != 0) {
            return NULL;
        }
    }
    const char *rel = name + plen;
    while (*rel == '/') {
        rel++;
    }
    if (*rel == '\0') {
        return NULL;
    }
    if (*rel == '/' || strstr(rel, "..") != NULL) {
        return NULL;
    }
    return rel;
}

static bool name_is_ignored(const char *rel)
{
    return strcasecmp(rel, ".DS_Store") == 0 ||
           strncmp(rel, "__MACOSX/", 9) == 0;
}

esp_err_t ah_zip_extract(const char *zip_path, const char *dest_dir,
                         const char *strip_prefix, int *out_files)
{
    if (out_files != NULL) {
        *out_files = 0;
    }
    zip_t z;
    esp_err_t err = zip_open(&z, zip_path);
    if (err != ESP_OK) {
        return err;
    }
    if (strip_prefix == NULL) {
        strip_prefix = "";
    }
    uint32_t pos = 0;
    zip_entry_t e;
    size_t total_out = 0;
    int files = 0;
    err = ESP_OK;

    while (cd_next(&z, &pos, &e)) {
        const char *rel = strip_entry(e.name, strip_prefix);
        if (rel == NULL || name_is_ignored(rel)) {
            continue;
        }
        char out_path[420];
        if (!ah_path_join(dest_dir, rel, out_path, sizeof(out_path))) {
            continue;
        }
        size_t name_len = strlen(e.name);
        if (name_len == 0) {
            continue;
        }
        if (e.name[name_len - 1] == '/') {
            ah_mkdir_p(out_path);
            continue;
        }
        if (e.method != 0 && e.method != 8) {
            ESP_LOGW(TAG, "unsupported method %u for %s", (unsigned)e.method,
                     rel);
            err = ESP_ERR_NOT_SUPPORTED;
            break;
        }
        if (e.usize > ZIP_MAX_ENTRY_OUT || total_out + e.usize > ZIP_MAX_TOTAL_OUT) {
            ESP_LOGW(TAG, "entry too large: %s (%u)", rel, (unsigned)e.usize);
            err = ESP_ERR_INVALID_SIZE;
            break;
        }
        /* Read the local header to locate the data. */
        uint8_t lh[30];
        if (fseek(z.f, (long)e.local_off, SEEK_SET) != 0 ||
            fread(lh, 1, 30, z.f) != 30 || rd32(lh) != ZIP_LOCAL_SIG) {
            err = ESP_FAIL;
            break;
        }
        long data_off = (long)e.local_off + 30 + rd16(lh + 26) + rd16(lh + 28);
        if (data_off < 0 || data_off + (long)e.csize > z.file_size) {
            err = ESP_FAIL;
            break;
        }
        uint8_t *comp = NULL;
        if (e.csize > 0) {
            comp = malloc(e.csize);
            if (comp == NULL) {
                err = ESP_ERR_NO_MEM;
                break;
            }
            if (fseek(z.f, data_off, SEEK_SET) != 0 ||
                fread(comp, 1, e.csize, z.f) != e.csize) {
                free(comp);
                err = ESP_FAIL;
                break;
            }
        }
        const uint8_t *payload = comp;
        size_t payload_len = e.csize;
        uint8_t *inflated = NULL;
        if (e.method == 8) {
            if (e.usize == 0) {
                payload = NULL;
                payload_len = 0;
            } else {
                inflated = malloc(e.usize);
                if (inflated == NULL) {
                    free(comp);
                    err = ESP_ERR_NO_MEM;
                    break;
                }
                size_t got = tinfl_decompress_mem_to_mem(
                    inflated, e.usize, comp, e.csize,
                    TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
                if (got == TINFL_DECOMPRESS_MEM_TO_MEM_FAILED ||
                    got != e.usize) {
                    ESP_LOGW(TAG, "inflate failed: %s (got %u of %u)", rel,
                             (unsigned)got, (unsigned)e.usize);
                    free(inflated);
                    free(comp);
                    err = ESP_FAIL;
                    break;
                }
                payload = inflated;
                payload_len = e.usize;
            }
        }
        char parent[512];
        size_t plen = strlen(out_path);
        if (plen >= sizeof(parent)) {
            free(inflated);
            free(comp);
            err = ESP_ERR_INVALID_SIZE;
            break;
        }
        memcpy(parent, out_path, plen + 1);
        char *slash = strrchr(parent, '/');
        if (slash != NULL && slash != parent) {
            *slash = '\0';
            ah_mkdir_p(parent);
        }
        FILE *out = fopen(out_path, "wb");
        bool ok = false;
        if (out != NULL) {
            size_t wrote =
                payload_len > 0 ? fwrite(payload, 1, payload_len, out) : 0;
            ok = (wrote == payload_len);
            fclose(out);
        }
        free(inflated);
        free(comp);
        if (!ok) {
            ESP_LOGW(TAG, "write failed: %s", out_path);
            err = ESP_FAIL;
            break;
        }
        total_out += payload_len;
        files++;
    }

    zip_close(&z);
    if (out_files != NULL) {
        *out_files = files;
    }
    return err;
}
