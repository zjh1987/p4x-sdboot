#include "bootmgr_ui.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "bootmgr_sd.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "fwlib.h"
#include "lvgl.h"

LV_FONT_DECLARE(p4x_font_18);
LV_FONT_DECLARE(p4x_font_24);

static const char *TAG = "P4X-UI";

#define SCR_W 480
#define SCR_H 480

#define COL_BG 0x0F1218
#define COL_CARD 0x1B2230
#define COL_CARD2 0x242C3E
#define COL_LINE 0x303A50
#define COL_TEXT 0xF2F5FA
#define COL_MUTED 0x96A2B8
#define COL_ACCENT 0x24D6B5
#define COL_PURPLE 0x6E7BFF
#define COL_DANGER 0xFF6B70
#define COL_DARKBTN 0x2B3348

typedef enum {
    JOB_NONE = 0,
    JOB_INSTALL,
    JOB_BACKUP,
} job_kind_t;

static lv_display_t *s_disp;
static esp_lcd_touch_handle_t s_touch;
static SemaphoreHandle_t s_job_lock;
static volatile bool s_job_active;
static job_kind_t s_job_kind;
static bool s_job_success;
static char s_job_project[FW_FIELD_LEN];
static char s_job_version[FW_FIELD_LEN];
static char s_job_message[FW_FILE_LEN];

static lv_obj_t *s_home;
static lv_obj_t *s_home_name;
static lv_obj_t *s_home_info;
static lv_obj_t *s_home_sd;
static lv_obj_t *s_home_start;
static lv_obj_t *s_home_backup;

static lv_obj_t *s_lib;
static lv_obj_t *s_lib_sub;
static lv_obj_t *s_lib_list;

static lv_obj_t *s_overlay;
static lv_obj_t *s_ov_spinner;
static lv_obj_t *s_ov_bar;
static lv_obj_t *s_ov_pct;
static lv_obj_t *s_ov_ok;

static uint16_t s_point_x;
static uint16_t s_point_y;
static volatile bool s_pressed;
static volatile TickType_t s_synth_until;
static volatile uint16_t s_synth_x;
static volatile uint16_t s_synth_y;

static const char *fw_error_cn(fw_err_t err)
{
    switch (err) {
    case FW_OK: return "";
    case FW_ERR_ARG: return "参数错误";
    case FW_ERR_NO_MEM: return "内存不足";
    case FW_ERR_IO: return "SD 卡读写错误";
    case FW_ERR_NO_PARTITION: return "缺少 ota_0 分区";
    case FW_ERR_TOO_SMALL: return "文件太小";
    case FW_ERR_BAD_MAGIC: return "不是 ESP 应用镜像";
    case FW_ERR_WRONG_CHIP: return "不是 ESP32-P4 固件";
    case FW_ERR_NO_HASH: return "缺少 SHA-256 校验";
    case FW_ERR_BAD_DESC: return "缺少应用描述";
    case FW_ERR_HASH_MISMATCH: return "SHA-256 不匹配";
    case FW_ERR_TOO_LARGE: return "镜像超过活动槽大小";
    case FW_ERR_NOT_INSTALLED: return "没有已安装系统";
    case FW_ERR_BACKUP: return "备份失败";
    case FW_ERR_ERASE: return "擦除失败";
    case FW_ERR_WRITE: return "写入失败";
    case FW_ERR_VERIFY: return "镜像校验失败";
    default: return "未知错误";
    }
}

static const char *stage_cn(const char *stage)
{
    if (strcmp(stage, "validate") == 0) return "正在校验镜像";
    if (strcmp(stage, "backup") == 0) return "正在备份当前系统";
    if (strcmp(stage, "erase") == 0) return "正在擦除活动槽";
    if (strcmp(stage, "write") == 0) return "正在写入活动槽";
    if (strcmp(stage, "verify") == 0) return "正在校验写入结果";
    if (strcmp(stage, "done") == 0) return "安装完成，正在重启";
    return "正在安装";
}

static void style_card(lv_obj_t *obj)
{
    lv_obj_set_style_bg_color(obj, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(obj, 16, 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_border_color(obj, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_shadow_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
}

static lv_obj_t *make_label(lv_obj_t *parent, const char *text,
                            const lv_font_t *font, uint32_t color,
                            int x, int y, int w, int h)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, w, h);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    return label;
}

static lv_obj_t *make_button(lv_obj_t *parent, const char *text,
                             int x, int y, int w, int h, uint32_t color,
                             lv_event_cb_t cb, void *user_data)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(btn, 14, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x343D52), LV_STATE_DISABLED);
    if (cb != NULL) {
        lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user_data);
    }

    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, &p4x_font_18, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(0x8791A6), LV_STATE_DISABLED);
    lv_obj_center(label);
    return btn;
}

static bool installed_matches(const bootmgr_fw_t *fw,
                              const bootmgr_installed_t *inst)
{
    return fw != NULL && fw->valid && inst != NULL && inst->valid &&
           fw->size == inst->size &&
           strcasecmp(fw->project, inst->project) == 0 &&
           strcasecmp(fw->version, inst->version) == 0;
}

static void update_home_locked(void)
{
    if (s_home == NULL) {
        return;
    }
    const bootmgr_installed_t *inst = fwlib_installed();
    if (inst->valid) {
        char info[96];
        snprintf(info, sizeof(info), "版本 %s · %.2f MB", inst->version,
                 (double)inst->size / (1024.0 * 1024.0));
        lv_label_set_text(s_home_name, inst->project);
        lv_label_set_text(s_home_info, info);
        lv_obj_remove_state(s_home_start, LV_STATE_DISABLED);
        lv_obj_remove_state(s_home_backup, LV_STATE_DISABLED);
    } else {
        lv_label_set_text(s_home_name, "未安装系统");
        lv_label_set_text(s_home_info, "请从 SD 固件库安装");
        lv_obj_add_state(s_home_start, LV_STATE_DISABLED);
        lv_obj_add_state(s_home_backup, LV_STATE_DISABLED);
    }

    if (bootmgr_sd_mounted()) {
        char sd[96];
        snprintf(sd, sizeof(sd), "SD 卡：已挂载 · %u MB · 固件 %d 个",
                 (unsigned)bootmgr_sd_capacity_mb(), fwlib_count());
        lv_label_set_text(s_home_sd, sd);
        lv_obj_set_style_text_color(s_home_sd, lv_color_hex(COL_ACCENT), 0);
    } else {
        lv_label_set_text(s_home_sd, "SD 卡：未挂载，请插入 FAT32 卡");
        lv_obj_set_style_text_color(s_home_sd, lv_color_hex(COL_DANGER), 0);
    }
}

static void install_btn_cb(lv_event_t *e)
{
    const int index = (int)(intptr_t)lv_event_get_user_data(e);
    if (!bootmgr_ui_start_install(index)) {
        ESP_LOGW(TAG, "install request %d rejected", index + 1);
    }
}

static void back_btn_cb(lv_event_t *e)
{
    (void)e;
    update_home_locked();
    lv_screen_load(s_home);
}

static void add_library_row_locked(lv_obj_t *parent, int index,
                                   const bootmgr_fw_t *fw)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, 432, 86);
    style_card(row);
    lv_obj_set_style_radius(row, 14, 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(row, lv_color_hex(COL_CARD2), 0);

    char main_text[96];
    const bool active = installed_matches(fw, fwlib_installed());
    if (fw->valid) {
        if (active) {
            snprintf(main_text, sizeof(main_text), "%s %s · 当前活动",
                     fw->project, fw->version);
        } else {
            snprintf(main_text, sizeof(main_text), "%s %s", fw->project,
                     fw->version);
        }
        lv_obj_t *title = make_label(row, main_text, &p4x_font_24, COL_TEXT,
                                     14, 9, 275, 30);
        lv_obj_set_style_text_color(title,
                                    lv_color_hex(active ? COL_ACCENT : COL_TEXT), 0);
        char detail[220];
        snprintf(detail, sizeof(detail), "%s · %.2f MB", fw->file,
                 (double)fw->size / (1024.0 * 1024.0));
        lv_obj_t *sub = make_label(row, detail, &p4x_font_18, COL_MUTED,
                                   14, 44, 275, 24);
        (void)sub;
        lv_obj_t *btn = make_button(row, "安装并启动", 294, 19, 122, 46,
                                    COL_PURPLE, install_btn_cb,
                                    (void *)(intptr_t)index);
        (void)btn;
    } else {
        lv_obj_t *title = make_label(row, fw->file, &p4x_font_18, COL_TEXT,
                                     14, 8, 275, 26);
        (void)title;
        lv_obj_t *sub = make_label(row, fw_error_cn(fw->error), &p4x_font_18,
                                   COL_DANGER, 14, 38, 275, 24);
        (void)sub;
        lv_obj_t *btn = make_button(row, "不可用", 294, 19, 122, 46,
                                    COL_DARKBTN, NULL, NULL);
        lv_obj_add_state(btn, LV_STATE_DISABLED);
    }
}

static void fill_library_locked(void)
{
    if (s_lib_list == NULL) {
        return;
    }
    lv_obj_clean(s_lib_list);
    const int count = fwlib_count();
    char sub[96];
    if (bootmgr_sd_mounted()) {
        snprintf(sub, sizeof(sub), "/sdcard/firmware · %d 个文件", count);
    } else {
        snprintf(sub, sizeof(sub), "SD 卡未挂载");
    }
    lv_label_set_text(s_lib_sub, sub);

    if (count == 0) {
        lv_obj_t *empty = make_label(s_lib_list,
                                     bootmgr_sd_mounted() ? "没有可用的固件" : "SD 卡未挂载",
                                     &p4x_font_24, COL_TEXT, 16, 36, 400, 30);
        lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_t *hint = make_label(s_lib_list, "固件文件放入 /sdcard/firmware",
                                    &p4x_font_18, COL_MUTED, 16, 78, 400, 24);
        lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
        return;
    }

    for (int i = 0; i < count; i++) {
        const bootmgr_fw_t *fw = fwlib_get(i);
        if (fw != NULL) {
            add_library_row_locked(s_lib_list, i, fw);
        }
    }
}

static void rescan_data(void)
{
    (void)bootmgr_sd_refresh();
    if (bootmgr_sd_mounted()) {
        (void)fwlib_rescan();
    } else {
        (void)fwlib_rescan(); /* clears the list when the folder is gone */
    }
    (void)fwlib_refresh_installed();
}

static void rescan_btn_cb(lv_event_t *e)
{
    (void)e;
    rescan_data();
    update_home_locked();
    if (lv_screen_active() == s_lib) {
        fill_library_locked();
    }
}

static void library_btn_cb(lv_event_t *e)
{
    (void)e;
    fill_library_locked();
    lv_screen_load(s_lib);
}

static void start_btn_cb(lv_event_t *e)
{
    (void)e;
    const fw_err_t err = fwlib_boot_installed();
    if (err != FW_OK) {
        ESP_LOGE(TAG, "boot failed: %s", fwlib_error_str(err));
        update_home_locked();
    }
}

static void backup_btn_cb(lv_event_t *e)
{
    (void)e;
    if (!bootmgr_ui_start_backup()) {
        ESP_LOGW(TAG, "backup request rejected");
    }
}

static void overlay_ok_cb(lv_event_t *e)
{
    (void)e;
    if (s_overlay != NULL) {
        lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
    }
    const bool was_backup = (s_job_kind == JOB_BACKUP && s_job_success);
    s_job_kind = JOB_NONE;
    s_job_active = false;
    s_job_success = false;
    if (s_job_lock != NULL) {
        xSemaphoreGive(s_job_lock);
    }

    if (was_backup) {
        rescan_data();
    }
    update_home_locked();
    if (lv_screen_active() == s_lib) {
        fill_library_locked();
    }
}

static void make_overlay_locked(const char *title, const char *subtitle,
                                bool progress)
{
    if (s_overlay != NULL) {
        lv_obj_del(s_overlay);
        s_overlay = NULL;
    }
    s_overlay = lv_obj_create(lv_layer_top());
    lv_obj_set_pos(s_overlay, 0, 0);
    lv_obj_set_size(s_overlay, SCR_W, SCR_H);
    lv_obj_set_style_bg_color(s_overlay, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_overlay, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_overlay, 0, 0);
    lv_obj_set_style_radius(s_overlay, 0, 0);
    lv_obj_set_style_pad_all(s_overlay, 0, 0);
    lv_obj_remove_flag(s_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *card = lv_obj_create(s_overlay);
    lv_obj_set_pos(card, 30, 105);
    lv_obj_set_size(card, 420, 270);
    style_card(card);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    make_label(card, title, &p4x_font_24, COL_TEXT, 20, 18, 380, 32);
    make_label(card, subtitle, &p4x_font_18, COL_ACCENT, 20, 54, 380, 26);
    lv_obj_t *stage = make_label(card, progress ? "正在安装，请勿断电" : "正在备份",
                                 &p4x_font_18, COL_MUTED, 20, 90, 380, 48);
    lv_label_set_long_mode(stage, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(stage, LV_TEXT_ALIGN_CENTER, 0);

    s_ov_spinner = NULL;
    s_ov_bar = NULL;
    s_ov_pct = NULL;
    if (progress) {
        s_ov_bar = lv_bar_create(card);
        lv_obj_set_pos(s_ov_bar, 30, 152);
        lv_obj_set_size(s_ov_bar, 360, 12);
        lv_bar_set_range(s_ov_bar, 0, 100);
        lv_obj_set_style_bg_color(s_ov_bar, lv_color_hex(COL_DARKBTN), 0);
        lv_obj_set_style_bg_color(s_ov_bar, lv_color_hex(COL_ACCENT),
                                  LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(s_ov_bar, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_opa(s_ov_bar, LV_OPA_COVER, LV_PART_INDICATOR);
        lv_obj_set_style_radius(s_ov_bar, 6, 0);
        lv_obj_set_style_radius(s_ov_bar, 6, LV_PART_INDICATOR);
        s_ov_pct = make_label(card, "0%", &p4x_font_18, COL_MUTED, 30, 172, 360, 24);
        lv_obj_set_style_text_align(s_ov_pct, LV_TEXT_ALIGN_CENTER, 0);
    } else {
        s_ov_spinner = lv_spinner_create(card);
        lv_obj_set_pos(s_ov_spinner, 186, 145);
        lv_obj_set_size(s_ov_spinner, 48, 48);
        lv_obj_set_style_arc_color(s_ov_spinner, lv_color_hex(COL_DARKBTN),
                                   LV_PART_MAIN);
        lv_obj_set_style_arc_color(s_ov_spinner, lv_color_hex(COL_ACCENT),
                                   LV_PART_INDICATOR);
    }

    s_ov_ok = make_button(card, "确认", 110, 210, 200, 44, COL_ACCENT,
                          overlay_ok_cb, NULL);
    lv_obj_add_flag(s_ov_ok, LV_OBJ_FLAG_HIDDEN);
}

static void update_progress_locked(int percent, const char *stage)
{
    if (s_overlay == NULL || s_ov_bar == NULL) {
        return;
    }
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    lv_bar_set_value(s_ov_bar, percent, LV_ANIM_OFF);
    char pct_text[16];
    snprintf(pct_text, sizeof(pct_text), "%d%%", percent);
    lv_label_set_text(s_ov_pct, pct_text);
    lv_obj_t *card = lv_obj_get_child(s_overlay, 0);
    lv_obj_t *stage_label = lv_obj_get_child(card, 2);
    lv_label_set_text(stage_label, stage_cn(stage));
}

static void generic_progress_cb(int percent, const char *stage, void *ctx)
{
    (void)ctx;
    if (lvgl_port_lock(0)) {
        update_progress_locked(percent, stage);
        lvgl_port_unlock();
    }
}

static void install_worker(void *arg)
{
    const int index = (int)(intptr_t)arg;
    char subtitle[80];
    snprintf(subtitle, sizeof(subtitle), "%s %s", s_job_project, s_job_version);
    if (lvgl_port_lock(0)) {
        make_overlay_locked("正在安装", subtitle, true);
        lvgl_port_unlock();
    }

    fw_err_t err = fwlib_install(index, generic_progress_cb, NULL);
    if (err == FW_OK) {
        if (lvgl_port_lock(0)) {
            update_progress_locked(100, "done");
            lvgl_port_unlock();
        }
        ESP_LOGI(TAG, "install ok; requesting one-shot boot");
        vTaskDelay(pdMS_TO_TICKS(800));
        err = fwlib_boot_installed();
    }

    if (err != FW_OK) {
        ESP_LOGE(TAG, "install failed: %s", fwlib_error_str(err));
        if (lvgl_port_lock(0)) {
            if (s_overlay != NULL) {
                lv_obj_t *card = lv_obj_get_child(s_overlay, 0);
                lv_label_set_text(lv_obj_get_child(card, 0), "安装失败");
                lv_label_set_text(lv_obj_get_child(card, 2), fw_error_cn(err));
                lv_obj_remove_flag(s_ov_ok, LV_OBJ_FLAG_HIDDEN);
            }
            lvgl_port_unlock();
        }
        s_job_success = false;
    }
    vTaskDelete(NULL);
}

static void backup_worker(void *arg)
{
    (void)arg;
    char subtitle[80];
    snprintf(subtitle, sizeof(subtitle), "%s %s", s_job_project, s_job_version);
    if (lvgl_port_lock(0)) {
        make_overlay_locked("正在备份", subtitle, false);
        lvgl_port_unlock();
    }

    char name[FW_FILE_LEN] = {0};
    fw_err_t err = fwlib_backup_installed(name, sizeof(name));
    if (lvgl_port_lock(0)) {
        if (s_overlay != NULL) {
            lv_obj_t *card = lv_obj_get_child(s_overlay, 0);
            if (err == FW_OK) {
                lv_label_set_text(lv_obj_get_child(card, 0), "备份完成");
                lv_label_set_text(lv_obj_get_child(card, 2),
                                  "备份文件已保存到 /sdcard/firmware");
                snprintf(s_job_message, sizeof(s_job_message), "%s", name);
                lv_label_set_text(lv_obj_get_child(card, 1), s_job_message);
                s_job_success = true;
            } else {
                lv_label_set_text(lv_obj_get_child(card, 0), "备份失败");
                lv_label_set_text(lv_obj_get_child(card, 2), fw_error_cn(err));
                s_job_success = false;
            }
            if (s_ov_spinner != NULL) {
                lv_obj_add_flag(s_ov_spinner, LV_OBJ_FLAG_HIDDEN);
            }
            lv_obj_remove_flag(s_ov_ok, LV_OBJ_FLAG_HIDDEN);
        }
        lvgl_port_unlock();
    }
    ESP_LOGI(TAG, "backup job: %s%s%s", fwlib_error_str(err),
             err == FW_OK ? " " : "", err == FW_OK ? name : "");
    vTaskDelete(NULL);
}

static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    if (s_synth_until != 0) {
        if ((int32_t)(s_synth_until - xTaskGetTickCount()) > 0) {
            data->point.x = s_synth_x;
            data->point.y = s_synth_y;
            data->state = LV_INDEV_STATE_PRESSED;
            return;
        }
        s_synth_until = 0;
    }
    if (s_pressed) {
        uint16_t x = s_point_x;
        uint16_t y = s_point_y;
        if (s_disp != NULL &&
            lv_display_get_rotation(s_disp) == LV_DISPLAY_ROTATION_180) {
            x = (uint16_t)(lv_display_get_horizontal_resolution(s_disp) - 1 - x);
            y = (uint16_t)(lv_display_get_vertical_resolution(s_disp) - 1 - y);
        }
        data->point.x = x;
        data->point.y = y;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

static void touch_task(void *arg)
{
    (void)arg;
    for (;;) {
        esp_lcd_touch_read_data(s_touch);
        esp_lcd_touch_point_data_t point = {0};
        uint8_t count = 0;
        esp_lcd_touch_get_data(s_touch, &point, &count, 1);
        if (count > 0) {
            s_point_x = point.x;
            s_point_y = point.y;
            s_pressed = true;
        } else {
            s_pressed = false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static void build_home_locked(void)
{
    s_home = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_home, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(s_home, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_home, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(s_home, 0, 0);

    make_label(s_home, "P4X 多系统启动器", &p4x_font_24, COL_TEXT, 24, 16, 432, 34);
    make_label(s_home, "SD 固件库与活动系统", &p4x_font_18, COL_MUTED,
               24, 52, 432, 24);

    lv_obj_t *card = lv_obj_create(s_home);
    lv_obj_set_pos(card, 24, 88);
    lv_obj_set_size(card, 432, 126);
    style_card(card);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    make_label(card, "当前活动系统", &p4x_font_18, COL_MUTED, 18, 12, 396, 24);
    s_home_name = make_label(card, "未安装系统", &p4x_font_24, COL_TEXT,
                             18, 40, 396, 34);
    s_home_info = make_label(card, "", &p4x_font_18, COL_ACCENT,
                             18, 82, 396, 26);

    s_home_sd = make_label(s_home, "", &p4x_font_18, COL_MUTED,
                           24, 226, 432, 26);

    s_home_start = make_button(s_home, "启动当前系统", 24, 266, 432, 56,
                               COL_ACCENT, start_btn_cb, NULL);
    make_button(s_home, "打开固件库", 24, 334, 212, 56, COL_PURPLE,
                library_btn_cb, NULL);
    s_home_backup = make_button(s_home, "备份当前系统", 244, 334, 212, 56,
                               COL_DARKBTN, backup_btn_cb, NULL);

    make_label(s_home, "固件文件放入 /sdcard/firmware", &p4x_font_18,
               COL_MUTED, 24, 404, 432, 24);
    make_label(s_home, "重启设备可回到本菜单", &p4x_font_18,
               COL_MUTED, 24, 432, 432, 24);
}

static void build_library_locked(void)
{
    s_lib = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_lib, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(s_lib, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_lib, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(s_lib, 0, 0);

    make_label(s_lib, "SD 固件库", &p4x_font_24, COL_TEXT, 24, 16, 300, 34);
    make_button(s_lib, "返回", 362, 14, 94, 38, COL_DARKBTN, back_btn_cb, NULL);
    s_lib_sub = make_label(s_lib, "", &p4x_font_18, COL_MUTED, 24, 54, 432, 24);

    s_lib_list = lv_obj_create(s_lib);
    lv_obj_set_pos(s_lib_list, 20, 84);
    lv_obj_set_size(s_lib_list, 440, 326);
    lv_obj_set_style_bg_opa(s_lib_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_lib_list, 0, 0);
    lv_obj_set_style_pad_all(s_lib_list, 4, 0);
    lv_obj_set_style_pad_row(s_lib_list, 8, 0);
    lv_obj_set_flex_flow(s_lib_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(s_lib_list, LV_DIR_VER);

    make_button(s_lib, "重新扫描", 24, 424, 432, 42, COL_DARKBTN,
                rescan_btn_cb, NULL);
}

bool bootmgr_ui_start_install(int index)
{
    if (s_job_lock == NULL || s_job_active ||
        xSemaphoreTake(s_job_lock, 0) != pdTRUE) {
        return false;
    }
    const bootmgr_fw_t *fw = fwlib_get(index);
    if (fw == NULL || !fw->valid) {
        xSemaphoreGive(s_job_lock);
        return false;
    }
    s_job_active = true;
    s_job_kind = JOB_INSTALL;
    s_job_success = false;
    snprintf(s_job_project, sizeof(s_job_project), "%s", fw->project);
    snprintf(s_job_version, sizeof(s_job_version), "%s", fw->version);
    if (xTaskCreatePinnedToCore(install_worker, "p4x_install", 8192,
                                (void *)(intptr_t)index, 4, NULL, 1) != pdPASS) {
        s_job_active = false;
        s_job_kind = JOB_NONE;
        xSemaphoreGive(s_job_lock);
        return false;
    }
    return true;
}

bool bootmgr_ui_start_backup(void)
{
    if (s_job_lock == NULL || s_job_active ||
        xSemaphoreTake(s_job_lock, 0) != pdTRUE) {
        return false;
    }
    const bootmgr_installed_t *inst = fwlib_installed();
    if (!inst->valid || !bootmgr_sd_mounted()) {
        xSemaphoreGive(s_job_lock);
        return false;
    }
    s_job_active = true;
    s_job_kind = JOB_BACKUP;
    s_job_success = false;
    snprintf(s_job_project, sizeof(s_job_project), "%s", inst->project);
    snprintf(s_job_version, sizeof(s_job_version), "%s", inst->version);
    if (xTaskCreatePinnedToCore(backup_worker, "p4x_backup", 8192, NULL, 4,
                                NULL, 1) != pdPASS) {
        s_job_active = false;
        s_job_kind = JOB_NONE;
        xSemaphoreGive(s_job_lock);
        return false;
    }
    return true;
}

bool bootmgr_ui_busy(void)
{
    return s_job_active;
}

void bootmgr_ui_inject_tap(int x, int y)
{
    if (x < 0 || y < 0 || x >= SCR_W || y >= SCR_H) {
        return;
    }
    /* LVGL rotates pointer input back from panel coordinates for the 180°
     * display.  Convert the logical tap into those native panel coordinates. */
    if (s_disp != NULL &&
        lv_display_get_rotation(s_disp) == LV_DISPLAY_ROTATION_180) {
        x = SCR_W - 1 - x;
        y = SCR_H - 1 - y;
    }
    s_synth_x = (uint16_t)x;
    s_synth_y = (uint16_t)y;
    s_synth_until = xTaskGetTickCount() + pdMS_TO_TICKS(120);
}

void bootmgr_ui_refresh(void)
{
    rescan_data();
    if (lvgl_port_lock(0)) {
        update_home_locked();
        if (lv_screen_active() == s_lib) {
            fill_library_locked();
        }
        lvgl_port_unlock();
    }
}

void bootmgr_ui_start(const m5_corep4x_display_t *display,
                      esp_lcd_touch_handle_t touch)
{
    if (display == NULL || display->panel == NULL) {
        ESP_LOGE(TAG, "no display handle");
        return;
    }
    /*
     * This is a cross-task job token, not a mutex: the LVGL task releases it
     * from the "OK" callback, while a console call or another LVGL callback
     * may have been the task that acquired it.  A mutex would trip FreeRTOS's
     * priority-inheritance ownership assertion; a binary semaphore is safe to
     * give from any task.
     */
    s_job_lock = xSemaphoreCreateBinary();
    if (s_job_lock == NULL) {
        ESP_LOGE(TAG, "job semaphore allocation failed");
        return;
    }
    xSemaphoreGive(s_job_lock);

    const lvgl_port_cfg_t port_cfg = {
        .task_priority = 6,
        .task_stack = 16384,
        .task_affinity = 1,
        .task_max_sleep_ms = 500,
        .task_stack_caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_DEFAULT,
        .timer_period_ms = 5,
    };
    if (lvgl_port_init(&port_cfg) != ESP_OK) {
        ESP_LOGE(TAG, "lvgl_port_init failed");
        return;
    }
    if (!lvgl_port_lock(0)) {
        return;
    }

    lvgl_port_display_cfg_t disp_cfg = {
        .panel_handle = display->panel,
        .buffer_size = SCR_W * 96,
        .double_buffer = 1,
        .hres = SCR_W,
        .vres = SCR_H,
        .monochrome = false,
        .rotation = {.swap_xy = 0, .mirror_x = 0, .mirror_y = 0},
        .color_format = LV_COLOR_FORMAT_RGB565,
        .flags = {
            .buff_dma = 0,
            .buff_spiram = 0,
            .sw_rotate = 1,
            .swap_bytes = 0,
            .full_refresh = 0,
            .direct_mode = 0,
        },
    };
    const lvgl_port_display_dsi_cfg_t dsi_cfg = {.flags = {.avoid_tearing = 0}};
    s_disp = lvgl_port_add_disp_dsi(&disp_cfg, &dsi_cfg);
    if (s_disp == NULL) {
        ESP_LOGE(TAG, "lvgl_port_add_disp_dsi failed");
        lvgl_port_unlock();
        return;
    }
    lv_display_set_rotation(s_disp, LV_DISPLAY_ROTATION_180);

    build_home_locked();
    build_library_locked();
    update_home_locked();
    lv_screen_load(s_home);

    s_touch = touch;
    if (s_touch != NULL) {
        lv_indev_t *indev = lv_indev_create();
        lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(indev, touch_read_cb);
        lv_indev_set_disp(indev, s_disp);
        if (lv_indev_get_read_timer(indev) != NULL) {
            lv_timer_set_period(lv_indev_get_read_timer(indev), 8);
        }
        if (xTaskCreatePinnedToCore(touch_task, "p4x_touch", 4096, NULL, 5,
                                    NULL, 0) != pdPASS) {
            ESP_LOGW(TAG, "touch task not started");
        }
        ESP_LOGI(TAG, "touch input up");
    } else {
        ESP_LOGW(TAG, "no touch handle; use the serial console");
    }

    lvgl_port_unlock();
    ESP_LOGI(TAG, "boot manager UI ready");
}
