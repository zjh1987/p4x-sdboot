#include "ah_apps.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "ah_log.h"
#include "ah_sd.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "AH-APPS";

static ah_app_t s_apps[AH_MAX_APPS];
static int s_count;
static SemaphoreHandle_t s_lock;

static const char *k_template_lua =
    "-- P4X AppHub Lua app\n"
    "-- Tap the on-screen home button (bottom-left) to return to the launcher.\n"
    "\n"
    "local root = lv_scr_act()\n"
    "lv_obj_clean(root)\n"
    "lv_obj_set_style_bg_color(root, 0x0F1218, 0)\n"
    "lv_obj_set_style_bg_opa(root, 255, 0)\n"
    "\n"
    "local title = lv_label_create(root)\n"
    "lv_label_set_text(title, \"Hello, AppHub!\")\n"
    "lv_obj_set_style_text_color(title, 0xFFFFFF, 0)\n"
    "lv_obj_set_style_text_font(title, LV_FONT_MONTSERRAT_24, 0)\n"
    "lv_obj_align(title, LV_ALIGN_CENTER, 0, -20)\n"
    "\n"
    "local sub = lv_label_create(root)\n"
    "lv_label_set_text(sub, \"tick: 0\")\n"
    "lv_obj_set_style_text_color(sub, 0x24D6B5, 0)\n"
    "lv_obj_set_style_text_font(sub, LV_FONT_MONTSERRAT_16, 0)\n"
    "lv_obj_align(sub, LV_ALIGN_CENTER, 0, 24)\n"
    "\n"
    "local tick = 0\n"
    "local t = tmr.create()\n"
    "t:alarm(1000, tmr.ALARM_AUTO, function()\n"
    "  tick = tick + 1\n"
    "  lv_label_set_text(sub, \"tick: \" .. tick)\n"
    "end)\n";

const char *ah_apps_template_lua(void) { return k_template_lua; }

void ah_apps_init(void)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
    }
    s_count = 0;
}

bool ah_apps_valid_id(const char *id)
{
    if (id == NULL) {
        return false;
    }
    size_t n = strlen(id);
    if (n == 0 || n >= AH_MAX_ID) {
        return false;
    }
    if (id[0] == '.' || id[0] == '-') {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)id[i];
        if (!(isalnum(c) || c == '_' || c == '-')) {
            return false;
        }
    }
    return true;
}

static void copy_str(char *dst, size_t dst_len, const char *src)
{
    if (dst_len == 0) {
        return;
    }
    size_t n = strlen(src);
    if (n >= dst_len) {
        n = dst_len - 1;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') {
        s++;
    }
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' ||
                     s[n - 1] == '\n')) {
        s[--n] = '\0';
    }
    return s;
}

/* Parse a holocubic-style key = value app.info file. */
static void parse_app_info(const char *path, ah_app_t *app)
{
    size_t len = 0;
    char *buf = ah_file_read(path, &len);
    if (buf == NULL) {
        return;
    }
    char *save = NULL;
    char *line = strtok_r(buf, "\n", &save);
    if (line != NULL && strlen(line) >= 3 && (unsigned char)line[0] == 0xEF &&
        (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF) {
        line += 3;
    }
    while (line != NULL) {
        char *l = trim(line);
        if (l[0] != '#' && l[0] != ';' && l[0] != '[' && l[0] != '\0') {
            char *eq = strchr(l, '=');
            if (eq != NULL) {
                *eq = '\0';
                char *k = trim(l);
                char *v = trim(eq + 1);
                if (strcmp(k, "name") == 0) {
                    snprintf(app->name, sizeof(app->name), "%s", v);
                } else if (strcmp(k, "name_zh_cn") == 0 && app->name[0] == '\0') {
                    snprintf(app->name, sizeof(app->name), "%s", v);
                } else if (strcmp(k, "version") == 0) {
                    snprintf(app->version, sizeof(app->version), "%s", v);
                } else if (strcmp(k, "description") == 0 ||
                           (strcmp(k, "description_zh_cn") == 0 &&
                            app->description[0] == '\0')) {
                    snprintf(app->description, sizeof(app->description), "%s", v);
                } else if (strcmp(k, "entry") == 0) {
                    snprintf(app->entry, sizeof(app->entry), "%s", v);
                } else if (strcmp(k, "icon") == 0) {
                    snprintf(app->icon, sizeof(app->icon), "%s", v);
                } else if (strcmp(k, "kind") == 0) {
                    snprintf(app->kind, sizeof(app->kind), "%s", v);
                } else if (strcmp(k, "category") == 0) {
                    snprintf(app->category, sizeof(app->category), "%s", v);
                }
            }
        }
        line = strtok_r(NULL, "\n", &save);
    }
    free(buf);
}

static void measure_dir(const char *dir, int depth, uint32_t *bytes, int *files)
{
    if (depth > 5) {
        return;
    }
    DIR *d = opendir(dir);
    if (d == NULL) {
        return;
    }
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }
        char child[600];
        int n = snprintf(child, sizeof(child), "%s/%s", dir, de->d_name);
        if (n <= 0 || (size_t)n >= sizeof(child)) {
            continue;
        }
        struct stat st;
        if (stat(child, &st) != 0) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            measure_dir(child, depth + 1, bytes, files);
        } else {
            *bytes += (uint32_t)st.st_size;
            (*files)++;
        }
    }
    closedir(d);
}

static bool load_app(const char *id, ah_app_t *app)
{
    memset(app, 0, sizeof(*app));
    copy_str(app->id, sizeof(app->id), id);
    char dir[300];
    snprintf(dir, sizeof(dir), AH_APPS_DIR "/%s", id);

    char info_path[340];
    snprintf(info_path, sizeof(info_path), "%s/app.info", dir);
    if (!ah_file_exists(info_path)) {
        return false;
    }
    parse_app_info(info_path, app);
    if (app->name[0] == '\0') {
        copy_str(app->name, sizeof(app->name), id);
    }
    if (app->entry[0] == '\0') {
        snprintf(app->entry, sizeof(app->entry), "main.lua");
    }
    if (app->icon[0] == '\0') {
        snprintf(app->icon, sizeof(app->icon), "main.png");
    }
    char entry_path[400];
    snprintf(entry_path, sizeof(entry_path), "%s/%s", dir, app->entry);
    if (!ah_file_exists(entry_path)) {
        return false;
    }
    char icon_path[400];
    snprintf(icon_path, sizeof(icon_path), "%s/%s", dir, app->icon);
    app->has_icon = ah_file_exists(icon_path);
    measure_dir(dir, 0, &app->size_bytes, &app->file_count);
    return true;
}

static int cmp_app(const void *a, const void *b)
{
    const ah_app_t *x = (const ah_app_t *)a;
    const ah_app_t *y = (const ah_app_t *)b;
    return strcasecmp(x->name, y->name);
}

int ah_apps_scan(void)
{
    if (s_lock == NULL) {
        ah_apps_init();
    }
    ah_app_t *found = calloc(AH_MAX_APPS, sizeof(ah_app_t));
    if (found == NULL) {
        return 0;
    }
    int n = 0;
    DIR *d = opendir(AH_APPS_DIR);
    if (d != NULL) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL && n < AH_MAX_APPS) {
            if (de->d_name[0] == '.') {
                continue;
            }
            if (!ah_apps_valid_id(de->d_name)) {
                continue;
            }
            char dir[300];
            snprintf(dir, sizeof(dir), AH_APPS_DIR "/%s", de->d_name);
            if (!ah_dir_exists(dir)) {
                continue;
            }
            if (load_app(de->d_name, &found[n])) {
                n++;
            }
        }
        closedir(d);
    }
    qsort(found, (size_t)n, sizeof(ah_app_t), cmp_app);

    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(s_apps, found, sizeof(ah_app_t) * (size_t)n);
    s_count = n;
    xSemaphoreGive(s_lock);
    free(found);
    ESP_LOGI(TAG, "scan: %d app(s)", n);
    ah_log_printf('I', "app scan: %d app(s)", n);
    return n;
}

int ah_apps_count(void)
{
    if (s_lock == NULL) {
        return 0;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = s_count;
    xSemaphoreGive(s_lock);
    return n;
}

bool ah_apps_get(int index, ah_app_t *out)
{
    if (s_lock == NULL || out == NULL) {
        return false;
    }
    bool ok = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (index >= 0 && index < s_count) {
        *out = s_apps[index];
        ok = true;
    }
    xSemaphoreGive(s_lock);
    return ok;
}

bool ah_apps_find(const char *id, ah_app_t *out)
{
    if (s_lock == NULL || id == NULL) {
        return false;
    }
    bool ok = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_apps[i].id, id) == 0) {
            if (out != NULL) {
                *out = s_apps[i];
            }
            ok = true;
            break;
        }
    }
    xSemaphoreGive(s_lock);
    return ok;
}

bool ah_apps_create(const char *id, const char *name, char *err, size_t errlen)
{
    if (!ah_apps_valid_id(id)) {
        if (err) {
            snprintf(err, errlen, "invalid app id (use a-z, 0-9, _ and -)");
        }
        return false;
    }
    char dir[300];
    snprintf(dir, sizeof(dir), AH_APPS_DIR "/%s", id);
    if (ah_dir_exists(dir)) {
        if (err) {
            snprintf(err, errlen, "app already exists");
        }
        return false;
    }
    if (ah_mkdir_p(dir) != ESP_OK) {
        if (err) {
            snprintf(err, errlen, "cannot create directory");
        }
        return false;
    }
    char info[600];
    char info_path[340];
    snprintf(info_path, sizeof(info_path), "%s/app.info", dir);
    snprintf(info, sizeof(info),
             "name = %s\n"
             "name_zh_cn = %s\n"
             "version = 0.1.0\n"
             "kind = app\n"
             "category = tool\n"
             "entry = main.lua\n"
             "icon = main.png\n"
             "description = Created on P4X AppHub\n",
             name != NULL && name[0] ? name : id,
             name != NULL && name[0] ? name : id);
    if (ah_file_write(info_path, info, strlen(info)) != ESP_OK) {
        if (err) {
            snprintf(err, errlen, "cannot write app.info");
        }
        return false;
    }
    char main_path[340];
    snprintf(main_path, sizeof(main_path), "%s/main.lua", dir);
    if (ah_file_write(main_path, k_template_lua, strlen(k_template_lua)) !=
        ESP_OK) {
        if (err) {
            snprintf(err, errlen, "cannot write main.lua");
        }
        return false;
    }
    return true;
}

void ah_apps_ensure_devrun(void)
{
    char dir[300];
    snprintf(dir, sizeof(dir), AH_APPS_DIR "/" AH_DEV_RUN_ID);
    if (ah_dir_exists(dir)) {
        char info_path[340];
        snprintf(info_path, sizeof(info_path), "%s/app.info", dir);
        if (!ah_file_exists(info_path)) {
            const char *info = "name = DevRun\n"
                               "name_zh_cn = 开发运行\n"
                               "version = 0.1.0\n"
                               "kind = app\n"
                               "category = tool\n"
                               "entry = main.lua\n"
                               "description = Web IDE quick run buffer\n";
            ah_file_write(info_path, info, strlen(info));
        }
        return;
    }
    if (ah_apps_create(AH_DEV_RUN_ID, "DevRun", NULL, 0)) {
        char main_path[340];
        snprintf(main_path, sizeof(main_path), "%s/main.lua", dir);
        const char *demo = "local root = lv_scr_act()\n"
                           "lv_obj_clean(root)\n"
                           "lv_obj_set_style_bg_color(root, 0x0F1218, 0)\n"
                           "lv_obj_set_style_bg_opa(root, 255, 0)\n"
                           "local l = lv_label_create(root)\n"
                           "lv_label_set_text(l, \"Hello from DevRun!\")\n"
                           "lv_obj_set_style_text_color(l, 0xFFFFFF, 0)\n"
                           "lv_obj_set_style_text_font(l, LV_FONT_MONTSERRAT_24, 0)\n"
                           "lv_obj_align(l, LV_ALIGN_CENTER, 0, 0)\n";
        ah_file_write(main_path, demo, strlen(demo));
    }
}
