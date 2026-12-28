#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "m5_corep4x/bsp.h"

LV_FONT_DECLARE(p4x_lab_font_18);
LV_FONT_DECLARE(p4x_lab_font_24);

static lv_display_t *s_disp;
static esp_lcd_touch_handle_t s_touch;
static lv_obj_t *s_pad;
static lv_obj_t *s_touch_label;
static lv_obj_t *s_uptime_label;
static lv_obj_t *s_power_label;
static uint16_t s_point_x;
static uint16_t s_point_y;
static volatile bool s_pressed;
static int s_touch_count;
static int s_theme;

static const uint32_t s_pad_colors[] = {
    0x123B3B, 0x2D2455, 0x4B2430, 0x23405B, 0x3B3B1E,
};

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

static void pad_cb(lv_event_t *e)
{
    (void)e;
    s_theme = (s_theme + 1) % (int)(sizeof(s_pad_colors) / sizeof(s_pad_colors[0]));
    lv_obj_set_style_bg_color(s_pad, lv_color_hex(s_pad_colors[s_theme]), 0);
    s_touch_count++;
    char text[64];
    snprintf(text, sizeof(text), "触摸次数：%d", s_touch_count);
    lv_label_set_text(s_touch_label, text);
}

static void timer_cb(lv_timer_t *timer)
{
    (void)timer;
    const uint32_t seconds = lv_tick_get() / 1000;
    char uptime[64];
    snprintf(uptime, sizeof(uptime), "运行时间：%02u:%02u:%02u",
             (unsigned)(seconds / 3600), (unsigned)((seconds / 60) % 60),
             (unsigned)(seconds % 60));
    lv_label_set_text(s_uptime_label, uptime);

    m5_corep4x_power_t pwr = {0};
    if (m5_corep4x_power_read(&pwr) == ESP_OK) {
        char power[80];
        snprintf(power, sizeof(power), "电池：%u mV · %s", (unsigned)pwr.battery_mv,
                 pwr.charging ? "正在充电" : "使用电池");
        lv_label_set_text(s_power_label, power);
    } else {
        lv_label_set_text(s_power_label, "电池：读取失败");
    }
}

static void build_ui(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x071218), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(scr, 0, 0);

    make_label(scr, "P4X 实验系统", &p4x_lab_font_24, 0xF2F5FA, 24, 18, 432, 34);
    make_label(scr, "SD 多固件验证", &p4x_lab_font_18, 0x8FD8CF, 24, 54, 432, 24);

    lv_obj_t *card = lv_obj_create(scr);
    lv_obj_set_pos(card, 24, 92);
    lv_obj_set_size(card, 432, 168);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x102229), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, 16, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0x28505A), 0);
    lv_obj_set_style_shadow_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    const esp_app_desc_t *desc = esp_app_get_description();
    char name[80];
    snprintf(name, sizeof(name), "%s %s", desc->project_name, desc->version);
    make_label(card, "当前运行固件", &p4x_lab_font_18, 0x8EA5B5, 18, 12, 396, 24);
    make_label(card, name, &p4x_lab_font_24, 0x24D6B5, 18, 38, 396, 34);
    lv_obj_t *detail = make_label(card, "活动槽 ota_0 · 由 SD 启动管理器安装",
                                  &p4x_lab_font_18, 0xF2F5FA, 18, 80, 396, 24);
    lv_obj_set_style_text_color(detail, lv_color_hex(0xD5E2E9), 0);
    make_label(card, "ESP32-P4 · 16 MB Flash · 32 MB PSRAM", &p4x_lab_font_18,
               0x8EA5B5, 18, 112, 396, 24);
    s_uptime_label = make_label(card, "运行时间：00:00:00", &p4x_lab_font_18,
                                0x8FD8CF, 18, 138, 396, 24);

    s_pad = lv_obj_create(scr);
    lv_obj_set_pos(s_pad, 24, 282);
    lv_obj_set_size(s_pad, 432, 112);
    lv_obj_set_style_bg_color(s_pad, lv_color_hex(s_pad_colors[0]), 0);
    lv_obj_set_style_bg_opa(s_pad, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_pad, 20, 0);
    lv_obj_set_style_border_width(s_pad, 1, 0);
    lv_obj_set_style_border_color(s_pad, lv_color_hex(0x38A99A), 0);
    lv_obj_set_style_shadow_width(s_pad, 0, 0);
    lv_obj_set_style_pad_all(s_pad, 0, 0);
    lv_obj_remove_flag(s_pad, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_pad, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_pad, pad_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *pad_text = make_label(s_pad, "点击这里切换主题色", &p4x_lab_font_24,
                                    0xF2F5FA, 24, 20, 384, 34);
    lv_obj_set_style_text_align(pad_text, LV_TEXT_ALIGN_CENTER, 0);
    s_touch_label = make_label(s_pad, "触摸次数：0", &p4x_lab_font_18,
                               0xD5E2E9, 24, 66, 384, 26);
    lv_obj_set_style_text_align(s_touch_label, LV_TEXT_ALIGN_CENTER, 0);

    s_power_label = make_label(scr, "电池：读取中", &p4x_lab_font_18,
                               0x8EA5B5, 24, 408, 432, 24);
    make_label(scr, "按复位键返回启动管理器", &p4x_lab_font_18, 0x8EA5B5,
               24, 438, 432, 24);

    lv_timer_create(timer_cb, 1000, NULL);
    timer_cb(NULL);
}

void app_main(void)
{
    m5_corep4x_set_fast_boot(true);
    m5_corep4x_display_t display = {0};
    ESP_ERROR_CHECK(m5_corep4x_display_new(3, &display));
    m5_corep4x_backlight_set(0);
    esp_lcd_touch_handle_t touch = NULL;
    esp_err_t err = m5_corep4x_touch_new(&touch);
    if (err != ESP_OK) {
        ESP_LOGW("P4X-LAB", "touch init: %s", esp_err_to_name(err));
    }

    const lvgl_port_cfg_t port_cfg = {
        .task_priority = 6,
        .task_stack = 16384,
        .task_affinity = 1,
        .task_max_sleep_ms = 500,
        .task_stack_caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_DEFAULT,
        .timer_period_ms = 5,
    };
    ESP_ERROR_CHECK(lvgl_port_init(&port_cfg));
    if (!lvgl_port_lock(0)) {
        return;
    }

    lvgl_port_display_cfg_t disp_cfg = {
        .panel_handle = display.panel,
        .buffer_size = 480 * 96,
        .double_buffer = 1,
        .hres = 480,
        .vres = 480,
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
        lvgl_port_unlock();
        return;
    }
    lv_display_set_rotation(s_disp, LV_DISPLAY_ROTATION_180);

    build_ui();
    s_touch = touch;
    if (s_touch != NULL) {
        lv_indev_t *indev = lv_indev_create();
        lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(indev, touch_read_cb);
        lv_indev_set_disp(indev, s_disp);
        if (lv_indev_get_read_timer(indev) != NULL) {
            lv_timer_set_period(lv_indev_get_read_timer(indev), 8);
        }
        xTaskCreatePinnedToCore(touch_task, "p4x_lab_touch", 4096, NULL, 5,
                                NULL, 0);
    }
    lvgl_port_unlock();
    m5_corep4x_backlight_set(75);
    ESP_LOGI("P4X-LAB", "P4X Lab started from ota_0");

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
