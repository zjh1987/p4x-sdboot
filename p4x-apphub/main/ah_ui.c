#include "ah_ui.h"

#include <stdio.h>
#include <string.h>

#include "ah_apps.h"
#include "ah_config.h"
#include "ah_lua.h"
#include "ah_net.h"
#include "ah_sd.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

LV_FONT_DECLARE(p4x_font_cn_16);
LV_FONT_DECLARE(p4x_font_cn_18);
LV_FONT_DECLARE(p4x_font_cn_24);

static const char *TAG = "AH-UI";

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
#define COL_WARN 0xFFB454

static lv_display_t *s_disp;
static esp_lcd_touch_handle_t s_touch;
static uint16_t s_point_x;
static uint16_t s_point_y;
static volatile bool s_pressed;

static lv_obj_t *s_home;
static lv_obj_t *s_lbl_ip;
static lv_obj_t *s_lbl_net;
static lv_obj_t *s_lbl_sd;
static lv_obj_t *s_lbl_err;
static lv_obj_t *s_lbl_count;
static lv_obj_t *s_grid;
static lv_obj_t *s_app_scr;
static lv_obj_t *s_home_btn;

static uint8_t s_brightness = 80;
static char s_last_ip[16];
static bool s_last_link;
static bool s_last_sd;
static int s_last_count = -1;

/* ------------------------------------------------------------ touch input */

static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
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

/* ------------------------------------------------------------- home screen */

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
                            const lv_font_t *font, uint32_t color, int x, int y,
                            int w, int h)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_pos(label, x, y);
    if (w > 0 && h > 0) {
        lv_obj_set_size(label, w, h);
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    }
    return label;
}

static lv_obj_t *make_button(lv_obj_t *parent, const char *text, int x, int y,
                             int w, int h, uint32_t color, lv_event_cb_t cb,
                             void *user_data)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(btn, 12, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    if (cb != NULL) {
        lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user_data);
    }
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, &p4x_font_cn_16, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(COL_TEXT), 0);
    lv_obj_center(label);
    return btn;
}

static void refresh_btn_cb(lv_event_t *e)
{
    (void)e;
    ah_apps_scan();
    ah_ui_refresh();
}

static void reboot_btn_cb(lv_event_t *e)
{
    (void)e;
    ESP_LOGW(TAG, "reboot requested from launcher");
    vTaskDelay(pdMS_TO_TICKS(80));
    esp_restart();
}

static void app_tile_cb(lv_event_t *e)
{
    int index = (int)(intptr_t)lv_event_get_user_data(e);
    ah_app_t app;
    if (ah_apps_get(index, &app)) {
        ESP_LOGI(TAG, "launch %s from launcher", app.id);
        ah_lua_launch(app.id);
    }
}

static void rebuild_grid_locked(void)
{
    if (s_grid == NULL) {
        return;
    }
    lv_obj_clean(s_grid);
    int n = ah_apps_count();
    if (n == 0) {
        lv_obj_t *hint = make_label(
            s_grid,
            ah_sd_mounted() ? "SD 卡上还没有应用\n请用浏览器打开设备地址创建或上传"
                            : "SD 卡未挂载",
            &p4x_font_cn_16, COL_MUTED, 8, 16, 420, 48);
        lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
        return;
    }
    for (int i = 0; i < n; i++) {
        ah_app_t app;
        if (!ah_apps_get(i, &app)) {
            continue;
        }
        lv_obj_t *tile = lv_button_create(s_grid);
        lv_obj_set_size(tile, 138, 86);
        lv_obj_set_style_bg_color(tile, lv_color_hex(COL_CARD2), 0);
        lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(tile, 14, 0);
        lv_obj_set_style_border_width(tile, 0, 0);
        lv_obj_set_style_shadow_width(tile, 0, 0);
        lv_obj_set_style_pad_all(tile, 0, 0);
        lv_obj_add_event_cb(tile, app_tile_cb, LV_EVENT_CLICKED,
                            (void *)(intptr_t)i);

        char initial[8];
        /* First UTF-8 character of the name, or "?" when empty. */
        if ((unsigned char)app.name[0] != 0) {
            int len = 1;
            unsigned char c = (unsigned char)app.name[0];
            if (c >= 0xF0) {
                len = 4;
            } else if (c >= 0xE0) {
                len = 3;
            } else if (c >= 0xC0) {
                len = 2;
            }
            if (len > (int)sizeof(initial) - 1) {
                len = 1;
            }
            memcpy(initial, app.name, (size_t)len);
            initial[len] = '\0';
        } else {
            strcpy(initial, "?");
        }
        lv_obj_t *lbl = make_label(tile, initial, &p4x_font_cn_24, COL_ACCENT, 12,
                                   8, 30, 30);
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_width(lbl, 30);

        lv_obj_t *name = make_label(tile, app.name, &p4x_font_cn_16, COL_TEXT, 12,
                                    40, 116, 22);
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_t *ver = make_label(tile, app.version, &p4x_font_cn_16, COL_MUTED,
                                   12, 62, 116, 18);
        lv_label_set_long_mode(ver, LV_LABEL_LONG_MODE_DOTS);
    }
}

static void update_status_locked(void)
{
    ah_net_info_t net;
    ah_net_get_info(&net);
    if (net.ip[0] != '\0') {
        char url[32];
        snprintf(url, sizeof(url), "http://%s/", net.ip);
        lv_label_set_text(s_lbl_ip, url);
        lv_obj_set_style_text_color(s_lbl_ip, lv_color_hex(COL_ACCENT), 0);
        lv_label_set_text(s_lbl_net,
                          "用电脑浏览器打开此地址：上传、编辑并运行 Lua 应用");
    } else if (net.link_up) {
        lv_label_set_text(s_lbl_ip, "已连接，等待获取 IP...");
        lv_obj_set_style_text_color(s_lbl_ip, lv_color_hex(COL_WARN), 0);
        lv_label_set_text(s_lbl_net, "正在通过 DHCP 获取地址，请稍候");
    } else {
        lv_label_set_text(s_lbl_ip, "未连接以太网");
        lv_obj_set_style_text_color(s_lbl_ip, lv_color_hex(COL_DANGER), 0);
        lv_label_set_text(s_lbl_net, "请插入网线，设备会自动获取 IP 并开启网页 IDE");
    }

    if (ah_sd_mounted()) {
        char sd[96];
        snprintf(sd, sizeof(sd), "SD 卡：已挂载 · %.1f GB · %d 个应用",
                 (double)ah_sd_capacity_mb() / 1024.0, ah_apps_count());
        lv_label_set_text(s_lbl_sd, sd);
        lv_obj_set_style_text_color(s_lbl_sd, lv_color_hex(COL_MUTED), 0);
    } else {
        lv_label_set_text(s_lbl_sd, "SD 卡：未挂载，请插入 FAT32 卡");
        lv_obj_set_style_text_color(s_lbl_sd, lv_color_hex(COL_DANGER), 0);
    }
    char cnt[32];
    snprintf(cnt, sizeof(cnt), "%d 个应用", ah_apps_count());
    lv_label_set_text(s_lbl_count, cnt);
}

static void build_home_locked(void)
{
    s_home = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_home, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(s_home, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_home, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(s_home, 0, 0);

    make_label(s_home, AH_NAME, &p4x_font_cn_24, COL_TEXT, 20, 14, 240, 34);
    make_button(s_home, "刷新", 316, 12, 68, 36, COL_CARD2, refresh_btn_cb, NULL);
    make_button(s_home, "重启", 392, 12, 68, 36, COL_CARD2, reboot_btn_cb, NULL);

    lv_obj_t *card = lv_obj_create(s_home);
    lv_obj_set_pos(card, 20, 60);
    lv_obj_set_size(card, 440, 122);
    style_card(card);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    make_label(card, "设备地址（以太网）", &p4x_font_cn_16, COL_MUTED, 18, 8, 300, 20);
    s_lbl_ip = make_label(card, "正在启动...", &p4x_font_cn_24, COL_TEXT, 18, 28,
                          404, 34);
    s_lbl_net = make_label(card, "", &p4x_font_cn_16, COL_MUTED, 18, 66, 404,
                           22);
    s_lbl_sd = make_label(card, "", &p4x_font_cn_16, COL_MUTED, 18, 92, 404,
                          22);

    make_label(s_home, "应用", &p4x_font_cn_18, COL_TEXT, 22, 190, 100, 26);
    s_lbl_count = make_label(s_home, "", &p4x_font_cn_16, COL_MUTED, 340, 194,
                             120, 22);
    lv_obj_set_style_text_align(s_lbl_count, LV_TEXT_ALIGN_RIGHT, 0);

    s_grid = lv_obj_create(s_home);
    lv_obj_set_pos(s_grid, 16, 220);
    lv_obj_set_size(s_grid, 448, 192);
    lv_obj_set_style_bg_color(s_grid, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(s_grid, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_grid, 16, 0);
    lv_obj_set_style_border_width(s_grid, 1, 0);
    lv_obj_set_style_border_color(s_grid, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_pad_all(s_grid, 10, 0);
    lv_obj_set_style_pad_row(s_grid, 8, 0);
    lv_obj_set_style_pad_column(s_grid, 8, 0);
    lv_obj_set_flex_flow(s_grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_scroll_dir(s_grid, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_grid, LV_SCROLLBAR_MODE_AUTO);

    s_lbl_err = make_label(s_home, "", &p4x_font_cn_16, COL_DANGER, 24, 424, 432,
                           24);
    lv_label_set_long_mode(s_lbl_err, LV_LABEL_LONG_MODE_DOTS);

    make_label(s_home, "P4X AppHub · 重置设备回到多系统菜单", &p4x_font_cn_16,
               COL_MUTED, 24, 450, 432, 22);
}

static void home_btn_cb(lv_event_t *e)
{
    (void)e;
    ah_lua_post_home();
}

static void build_overlay_locked(void)
{
    lv_obj_t *top = lv_layer_top();
    s_home_btn = lv_button_create(top);
    lv_obj_set_pos(s_home_btn, 8, 432);
    lv_obj_set_size(s_home_btn, 76, 40);
    lv_obj_set_style_bg_color(s_home_btn, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(s_home_btn, LV_OPA_80, 0);
    lv_obj_set_style_radius(s_home_btn, 20, 0);
    lv_obj_set_style_border_width(s_home_btn, 1, 0);
    lv_obj_set_style_border_color(s_home_btn, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_shadow_width(s_home_btn, 0, 0);
    lv_obj_add_event_cb(s_home_btn, home_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lbl = lv_label_create(s_home_btn);
    lv_label_set_text(lbl, "返回");
    lv_obj_set_style_text_font(lbl, &p4x_font_cn_16, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(COL_TEXT), 0);
    lv_obj_center(lbl);
    lv_obj_add_flag(s_home_btn, LV_OBJ_FLAG_HIDDEN);
}

/* --------------------------------------------------------------- public API */

void ah_ui_start(const m5_corep4x_display_t *display,
                 esp_lcd_touch_handle_t touch)
{
    if (display == NULL || display->panel == NULL) {
        ESP_LOGE(TAG, "no display handle");
        return;
    }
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
#if LV_USE_THEME_DEFAULT
    lv_display_set_theme(
        s_disp,
        lv_theme_default_init(s_disp, lv_palette_main(LV_PALETTE_TEAL),
                              lv_palette_main(LV_PALETTE_RED), true,
                              &p4x_font_cn_16));
#endif
    build_home_locked();
    build_overlay_locked();
    update_status_locked();
    rebuild_grid_locked();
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
        if (xTaskCreatePinnedToCore(touch_task, "ah_touch", 4096, NULL, 5,
                                    NULL, 0) != pdPASS) {
            ESP_LOGW(TAG, "touch task not started");
        }
    } else {
        ESP_LOGW(TAG, "no touch handle");
    }
    lvgl_port_unlock();
    ESP_LOGI(TAG, "launcher UI ready");
}

void ah_ui_refresh(void)
{
    if (s_home == NULL) {
        return;
    }
    if (lvgl_port_lock(0)) {
        rebuild_grid_locked();
        update_status_locked();
        lvgl_port_unlock();
    }
}

void ah_ui_poll(void)
{
    if (s_home == NULL) {
        return;
    }
    ah_net_info_t net;
    ah_net_get_info(&net);
    bool sd = ah_sd_mounted();
    int count = ah_apps_count();
    if (strcmp(net.ip, s_last_ip) == 0 && net.link_up == s_last_link &&
        sd == s_last_sd && count == s_last_count) {
        return;
    }
    snprintf(s_last_ip, sizeof(s_last_ip), "%s", net.ip);
    s_last_link = net.link_up;
    s_last_sd = sd;
    s_last_count = count;
    if (lvgl_port_lock(0)) {
        update_status_locked();
        if (lv_screen_active() == s_home) {
            rebuild_grid_locked();
        }
        lvgl_port_unlock();
    }
}

void ah_ui_app_begin(const char *app_name)
{
    (void)app_name;
    if (s_home == NULL) {
        return;
    }
    if (lvgl_port_lock(0)) {
        if (s_app_scr != NULL) {
            lv_obj_del(s_app_scr);
            s_app_scr = NULL;
        }
        s_app_scr = lv_obj_create(NULL);
        lv_obj_set_style_bg_color(s_app_scr, lv_color_hex(COL_BG), 0);
        lv_obj_set_style_bg_opa(s_app_scr, LV_OPA_COVER, 0);
        lv_obj_remove_flag(s_app_scr, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_pad_all(s_app_scr, 0, 0);
        lv_screen_load(s_app_scr);
        if (s_home_btn != NULL) {
            lv_obj_remove_flag(s_home_btn, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_to_index(s_home_btn, -1);
        }
        if (s_lbl_err != NULL) {
            lv_label_set_text(s_lbl_err, "");
        }
        lvgl_port_unlock();
    }
}

void ah_ui_app_end(void)
{
    if (s_home == NULL) {
        return;
    }
    if (lvgl_port_lock(0)) {
        if (s_home_btn != NULL) {
            lv_obj_add_flag(s_home_btn, LV_OBJ_FLAG_HIDDEN);
        }
        if (s_app_scr != NULL) {
            lv_obj_del(s_app_scr);
            s_app_scr = NULL;
        }
        lv_screen_load(s_home);
        rebuild_grid_locked();
        update_status_locked();
        lvgl_port_unlock();
    }
}

void ah_ui_set_error(const char *msg)
{
    if (s_lbl_err == NULL) {
        return;
    }
    if (lvgl_port_lock(0)) {
        lv_label_set_text(s_lbl_err, msg != NULL ? msg : "");
        lvgl_port_unlock();
    }
}

void ah_ui_set_brightness(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    s_brightness = percent;
    m5_corep4x_backlight_set(percent);
}

uint8_t ah_ui_get_brightness(void) { return s_brightness; }
