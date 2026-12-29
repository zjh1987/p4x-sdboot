#include "ah_screen.h"

#include <stdlib.h>
#include <string.h>

#include "esp_lvgl_port.h"
#include "esp_log.h"
#include "lvgl.h"

static const char *TAG = "AH-SCREEN";

static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

esp_err_t ah_screen_capture_bmp(uint8_t **out_buf, size_t *out_len)
{
    if (out_buf == NULL || out_len == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out_buf = NULL;
    *out_len = 0;
    if (!lvgl_port_lock(0)) {
        return ESP_ERR_TIMEOUT;
    }
    lv_obj_t *scr = lv_screen_active();
    lv_draw_buf_t *snap = NULL;
    if (scr != NULL) {
        snap = lv_snapshot_take(scr, LV_COLOR_FORMAT_XRGB8888);
    }
    lvgl_port_unlock();
    if (snap == NULL) {
        return ESP_FAIL;
    }
    uint32_t w = snap->header.w;
    uint32_t h = snap->header.h;
    uint32_t stride = snap->header.stride;
    const uint8_t *src = snap->data;
    if (w == 0 || h == 0 || stride < w * 4) {
        lv_draw_buf_destroy(snap);
        return ESP_FAIL;
    }
    size_t row_size = ((size_t)w * 3 + 3) & ~(size_t)3;
    size_t total = 54 + row_size * h;
    uint8_t *bmp = calloc(1, total);
    if (bmp == NULL) {
        lv_draw_buf_destroy(snap);
        return ESP_ERR_NO_MEM;
    }
    /* BITMAPFILEHEADER */
    bmp[0] = 'B';
    bmp[1] = 'M';
    put_le32(bmp + 2, (uint32_t)total);
    put_le32(bmp + 10, 54);
    /* BITMAPINFOHEADER */
    put_le32(bmp + 14, 40);
    put_le32(bmp + 18, w);
    put_le32(bmp + 22, h);
    put_le16(bmp + 26, 1);
    put_le16(bmp + 28, 24);
    put_le32(bmp + 30, 0);
    put_le32(bmp + 34, (uint32_t)(row_size * h));
    put_le32(bmp + 38, 2835);
    put_le32(bmp + 42, 2835);
    /* Pixels, bottom-up.  LVGL XRGB8888 is stored as B,G,R,X. */
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *srow = src + (size_t)(h - 1 - y) * stride;
        uint8_t *drow = bmp + 54 + (size_t)y * row_size;
        for (uint32_t x = 0; x < w; x++) {
            drow[x * 3 + 0] = srow[x * 4 + 0];
            drow[x * 3 + 1] = srow[x * 4 + 1];
            drow[x * 3 + 2] = srow[x * 4 + 2];
        }
    }
    lv_draw_buf_destroy(snap);
    *out_buf = bmp;
    *out_len = total;
    ESP_LOGD(TAG, "captured %ux%u bmp (%u bytes)", (unsigned)w, (unsigned)h,
             (unsigned)total);
    return ESP_OK;
}
