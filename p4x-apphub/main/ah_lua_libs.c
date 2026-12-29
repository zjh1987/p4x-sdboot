/* Lua standard modules for P4X AppHub apps: app, tmr, key, file, sys, wifi,
 * http, sjson, log and an overridden print.  The API mirrors the holocubic
 * Lua platform where practical so existing apps are easy to port. */

#include "ah_lua_int.h"

#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "ah_apps.h"
#include "ah_config.h"
#include "ah_log.h"
#include "ah_lua.h"
#include "ah_net.h"
#include "ah_sd.h"
#include "ah_ui.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lauxlib.h"
#include "lua.h"

static const char *TAG = "AH-LUALS";

static char s_app_id[AH_MAX_ID];
static char s_app_dir[160];

/* ------------------------------------------------------------------ helpers */

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static const char *norm_path(lua_State *L, int idx, char *out, size_t out_len)
{
    const char *p = luaL_checkstring(L, idx);
    if (!ah_path_norm(p, out, out_len)) {
        luaL_error(L, "invalid path: %s", p);
    }
    return out;
}

/* -------------------------------------------------------------------- print */

static int l_print(lua_State *L)
{
    int n = lua_gettop(L);
    char line[AH_LOG_LINE_MAX];
    size_t pos = 0;
    line[0] = '\0';
    for (int i = 1; i <= n; i++) {
        size_t len = 0;
        const char *s = luaL_tolstring(L, i, &len);
        if (pos + (i > 1 ? 1 : 0) + len + 1 >= sizeof(line)) {
            len = sizeof(line) - pos - 2;
        }
        if (i > 1 && pos < sizeof(line) - 1) {
            line[pos++] = '\t';
        }
        if (len > 0) {
            memcpy(line + pos, s, len);
            pos += len;
        }
        line[pos] = '\0';
        lua_pop(L, 1);
    }
    ah_log_printf('I', "[%s] %s", s_app_id, line);
    return 0;
}

/* ---------------------------------------------------------------- app / sys */

static int l_app_exit(lua_State *L)
{
    (void)L;
    ah_lua_request_stop();
    return 0;
}

static int l_app_exiting(lua_State *L)
{
    lua_pushboolean(L, ah_lua_stop_requested());
    return 1;
}

static void push_app_table(lua_State *L, const ah_app_t *a)
{
    lua_createtable(L, 0, 8);
    lua_pushstring(L, a->id);
    lua_setfield(L, -2, "id");
    lua_pushstring(L, a->name);
    lua_setfield(L, -2, "name");
    lua_pushstring(L, a->version);
    lua_setfield(L, -2, "version");
    lua_pushstring(L, a->description);
    lua_setfield(L, -2, "description");
    lua_pushstring(L, a->entry);
    lua_setfield(L, -2, "entry");
    lua_pushstring(L, a->kind);
    lua_setfield(L, -2, "kind");
    lua_pushstring(L, a->category);
    lua_setfield(L, -2, "category");
    char dir[200];
    snprintf(dir, sizeof(dir), AH_APPS_DIR "/%s", a->id);
    lua_pushstring(L, dir);
    lua_setfield(L, -2, "dir");
}

static int l_app_list(lua_State *L)
{
    int n = ah_apps_count();
    lua_createtable(L, n, 0);
    int idx = 1;
    for (int i = 0; i < n; i++) {
        ah_app_t a;
        if (ah_apps_get(i, &a)) {
            push_app_table(L, &a);
            lua_rawseti(L, -2, idx++);
        }
    }
    return 1;
}

static int l_app_current(lua_State *L)
{
    ah_app_t a;
    if (!ah_apps_find(s_app_id, &a)) {
        lua_pushnil(L);
        return 1;
    }
    push_app_table(L, &a);
    return 1;
}

static int l_app_launch(lua_State *L)
{
    const char *id = luaL_checkstring(L, 1);
    if (!ah_apps_find(id, NULL)) {
        lua_pushnil(L);
        lua_pushfstring(L, "app not found: %s", id);
        return 2;
    }
    lua_pushboolean(L, ah_lua_launch(id));
    return 1;
}

static int l_app_rescan(lua_State *L)
{
    int n = ah_apps_scan();
    ah_ui_refresh();
    lua_pushinteger(L, n);
    return 1;
}

static int l_app_route_base(lua_State *L)
{
    lua_pushfstring(L, "/apps/%s", s_app_id);
    return 1;
}

static int l_sys_version(lua_State *L)
{
    lua_pushstring(L, AH_VERSION);
    return 1;
}

static int l_sys_getip(lua_State *L)
{
    ah_net_info_t info;
    ah_net_get_info(&info);
    if (info.ip[0] == '\0') {
        lua_pushnil(L);
    } else {
        lua_pushstring(L, info.ip);
    }
    return 1;
}

static int l_sys_info(lua_State *L)
{
    ah_net_info_t net;
    ah_net_get_info(&net);
    lua_createtable(L, 0, 12);
    lua_pushstring(L, AH_VERSION);
    lua_setfield(L, -2, "version");
    lua_pushstring(L, net.ip);
    lua_setfield(L, -2, "ip");
    lua_pushstring(L, net.mac);
    lua_setfield(L, -2, "mac");
    lua_pushboolean(L, net.link_up);
    lua_setfield(L, -2, "link_up");
    lua_pushboolean(L, ah_sd_mounted());
    lua_setfield(L, -2, "sd_mounted");
    lua_pushinteger(L, (lua_Integer)ah_sd_capacity_mb());
    lua_setfield(L, -2, "sd_total_mb");
    lua_pushinteger(L, (lua_Integer)(ah_sd_free_bytes() / (1024 * 1024)));
    lua_setfield(L, -2, "sd_free_mb");
    lua_pushinteger(L, (lua_Integer)(esp_timer_get_time() / 1000));
    lua_setfield(L, -2, "uptime_ms");
    lua_pushinteger(L, (lua_Integer)esp_get_free_heap_size());
    lua_setfield(L, -2, "heap_free");
    lua_pushstring(L, s_app_id);
    lua_setfield(L, -2, "app");
    return 1;
}

static int l_sys_setbrightness(lua_State *L)
{
    int pct = (int)luaL_checkinteger(L, 1);
    if (pct < 0) {
        pct = 0;
    }
    if (pct > 100) {
        pct = 100;
    }
    ah_ui_set_brightness((uint8_t)pct);
    return 0;
}

static int l_sys_getbrightness(lua_State *L)
{
    lua_pushinteger(L, ah_ui_get_brightness());
    return 1;
}

static int l_sys_millis(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)(esp_timer_get_time() / 1000));
    return 1;
}

static int l_sys_time(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)time(NULL));
    return 1;
}

static int l_sys_localtime(lua_State *L)
{
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    lua_createtable(L, 0, 8);
    lua_pushinteger(L, tm_now.tm_year + 1900);
    lua_setfield(L, -2, "year");
    lua_pushinteger(L, tm_now.tm_mon + 1);
    lua_setfield(L, -2, "month");
    lua_pushinteger(L, tm_now.tm_mday);
    lua_setfield(L, -2, "day");
    lua_pushinteger(L, tm_now.tm_hour);
    lua_setfield(L, -2, "hour");
    lua_pushinteger(L, tm_now.tm_min);
    lua_setfield(L, -2, "min");
    lua_pushinteger(L, tm_now.tm_sec);
    lua_setfield(L, -2, "sec");
    lua_pushinteger(L, tm_now.tm_wday);
    lua_setfield(L, -2, "wday");
    lua_pushinteger(L, tm_now.tm_yday);
    lua_setfield(L, -2, "yday");
    return 1;
}

static int l_sys_delay(lua_State *L)
{
    lua_Integer ms = luaL_checkinteger(L, 1);
    if (ms < 0) {
        ms = 0;
    }
    if (ms > 60000) {
        ms = 60000;
    }
    vTaskDelay(pdMS_TO_TICKS((uint32_t)ms));
    return 0;
}

static int l_sys_reboot(lua_State *L)
{
    (void)L;
    ah_log_printf('W', "reboot requested by app %s", s_app_id);
    vTaskDelay(pdMS_TO_TICKS(100));
    esp_restart();
    return 0;
}

static int l_sys_heap(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)esp_get_free_heap_size());
    lua_pushinteger(L, (lua_Integer)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    return 2;
}

static int l_sys_sdcard(lua_State *L)
{
    lua_createtable(L, 0, 3);
    lua_pushboolean(L, ah_sd_mounted());
    lua_setfield(L, -2, "mounted");
    lua_pushinteger(L, (lua_Integer)ah_sd_capacity_mb());
    lua_setfield(L, -2, "total_mb");
    lua_pushinteger(L, (lua_Integer)(ah_sd_free_bytes() / (1024 * 1024)));
    lua_setfield(L, -2, "free_mb");
    return 1;
}

/* --------------------------------------------------------------------- tmr */

#define AH_MAX_TIMERS 24

typedef struct {
    bool used;
    bool active;
    bool autoreload;
    uint32_t period_ms;
    uint32_t next_ms;
    int fn_ref;
    int ud_ref;
} ah_timer_slot_t;

typedef struct {
    int slot;
} ah_timer_ud_t;

static ah_timer_slot_t s_timers[AH_MAX_TIMERS];

static int l_tmr_create(lua_State *L)
{
    int slot = -1;
    for (int i = 0; i < AH_MAX_TIMERS; i++) {
        if (!s_timers[i].used) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        return luaL_error(L, "too many timers");
    }
    ah_timer_slot_t *t = &s_timers[slot];
    memset(t, 0, sizeof(*t));
    t->used = true;
    t->fn_ref = LUA_NOREF;
    t->ud_ref = LUA_NOREF;
    ah_timer_ud_t *ud = lua_newuserdatauv(L, sizeof(*ud), 0);
    ud->slot = slot;
    luaL_setmetatable(L, "ah.timer");
    t->ud_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_rawgeti(L, LUA_REGISTRYINDEX, t->ud_ref);
    return 1;
}

static ah_timer_slot_t *check_timer(lua_State *L)
{
    ah_timer_ud_t *ud = luaL_checkudata(L, 1, "ah.timer");
    if (ud->slot < 0 || ud->slot >= AH_MAX_TIMERS ||
        !s_timers[ud->slot].used) {
        luaL_error(L, "timer released");
    }
    return &s_timers[ud->slot];
}

static int l_timer_alarm(lua_State *L)
{
    ah_timer_slot_t *t = check_timer(L);
    lua_Integer ms = luaL_checkinteger(L, 2);
    lua_Integer mode = luaL_optinteger(L, 3, 0);
    luaL_checktype(L, 4, LUA_TFUNCTION);
    if (ms < 1) {
        ms = 1;
    }
    t->period_ms = (uint32_t)ms;
    t->autoreload = (mode != 0);
    if (t->fn_ref != LUA_NOREF) {
        luaL_unref(L, LUA_REGISTRYINDEX, t->fn_ref);
    }
    lua_pushvalue(L, 4);
    t->fn_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    t->next_ms = now_ms() + t->period_ms;
    t->active = true;
    return 0;
}

static int l_timer_stop(lua_State *L)
{
    ah_timer_slot_t *t = check_timer(L);
    t->active = false;
    return 0;
}

static int l_timer_unregister(lua_State *L)
{
    ah_timer_ud_t *ud = luaL_checkudata(L, 1, "ah.timer");
    if (ud->slot >= 0 && ud->slot < AH_MAX_TIMERS &&
        s_timers[ud->slot].used) {
        ah_timer_slot_t *t = &s_timers[ud->slot];
        if (t->fn_ref != LUA_NOREF) {
            luaL_unref(L, LUA_REGISTRYINDEX, t->fn_ref);
        }
        if (t->ud_ref != LUA_NOREF) {
            luaL_unref(L, LUA_REGISTRYINDEX, t->ud_ref);
        }
        memset(t, 0, sizeof(*t));
        t->fn_ref = LUA_NOREF;
        t->ud_ref = LUA_NOREF;
    }
    ud->slot = -1;
    return 0;
}

static int l_tmr_delay(lua_State *L)
{
    return l_sys_delay(L);
}

static void run_timers(lua_State *L)
{
    uint32_t now = now_ms();
    for (int i = 0; i < AH_MAX_TIMERS; i++) {
        ah_timer_slot_t *t = &s_timers[i];
        if (!t->used || !t->active || t->fn_ref == LUA_NOREF) {
            continue;
        }
        if ((int32_t)(now - t->next_ms) < 0) {
            continue;
        }
        if (t->autoreload) {
            t->next_ms = now + t->period_ms;
        } else {
            t->active = false;
        }
        int fn_ref = t->fn_ref;
        int ud_ref = t->ud_ref;
        if (lua_checkstack(L, 4) == 0) {
            continue;
        }
        lua_rawgeti(L, LUA_REGISTRYINDEX, fn_ref);
        int nargs = 0;
        if (ud_ref != LUA_NOREF) {
            lua_rawgeti(L, LUA_REGISTRYINDEX, ud_ref);
            nargs = 1;
        }
        if (lua_pcall(L, nargs, 0, 0) != LUA_OK) {
            const char *msg = lua_tostring(L, -1);
            if (!ah_lua_stop_requested()) {
                ah_log_printf('E', "[%s] timer error: %s", s_app_id,
                              msg ? msg : "?");
            }
            lua_pop(L, 1);
        }
        if (ah_lua_stop_requested()) {
            break;
        }
    }
}

/* --------------------------------------------------------------------- key */

#define AH_KEY_COUNT 8
static int s_key_refs[AH_KEY_COUNT];
static int s_key_any_ref = LUA_NOREF;

static void clear_key_refs(lua_State *L)
{
    for (int i = 0; i < AH_KEY_COUNT; i++) {
        if (s_key_refs[i] != LUA_NOREF) {
            if (L != NULL) {
                luaL_unref(L, LUA_REGISTRYINDEX, s_key_refs[i]);
            }
            s_key_refs[i] = LUA_NOREF;
        }
    }
    if (s_key_any_ref != LUA_NOREF) {
        if (L != NULL) {
            luaL_unref(L, LUA_REGISTRYINDEX, s_key_any_ref);
        }
        s_key_any_ref = LUA_NOREF;
    }
}

static int l_key_on(lua_State *L)
{
    if (lua_isfunction(L, 1)) {
        if (s_key_any_ref != LUA_NOREF) {
            luaL_unref(L, LUA_REGISTRYINDEX, s_key_any_ref);
        }
        lua_pushvalue(L, 1);
        s_key_any_ref = luaL_ref(L, LUA_REGISTRYINDEX);
        return 0;
    }
    int code = (int)luaL_checkinteger(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    if (code >= 0 && code < AH_KEY_COUNT) {
        if (s_key_refs[code] != LUA_NOREF) {
            luaL_unref(L, LUA_REGISTRYINDEX, s_key_refs[code]);
        }
        lua_pushvalue(L, 2);
        s_key_refs[code] = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    return 0;
}

static int l_key_off(lua_State *L)
{
    if (lua_isinteger(L, 1)) {
        int code = (int)lua_tointeger(L, 1);
        if (code >= 0 && code < AH_KEY_COUNT &&
            s_key_refs[code] != LUA_NOREF) {
            luaL_unref(L, LUA_REGISTRYINDEX, s_key_refs[code]);
            s_key_refs[code] = LUA_NOREF;
        }
        return 0;
    }
    clear_key_refs(L);
    return 0;
}

bool ah_lua_libs_dispatch_key(lua_State *L, int code, int evt)
{
    int ref = (code >= 0 && code < AH_KEY_COUNT) ? s_key_refs[code]
                                                 : LUA_NOREF;
    if (ref == LUA_NOREF) {
        ref = s_key_any_ref;
    }
    if (ref == LUA_NOREF) {
        return false;
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
    lua_pushinteger(L, code);
    lua_pushinteger(L, evt);
    if (lua_pcall(L, 2, 0, 0) != LUA_OK) {
        const char *msg = lua_tostring(L, -1);
        if (!ah_lua_stop_requested()) {
            ah_log_printf('E', "[%s] key handler error: %s", s_app_id,
                          msg ? msg : "?");
        }
        lua_pop(L, 1);
    }
    return true;
}

/* -------------------------------------------------------------------- file */

typedef struct {
    FILE *f;
} ah_file_ud_t;

static int l_file_listdir(lua_State *L)
{
    char path[300];
    if (lua_gettop(L) >= 1 && !lua_isnil(L, 1)) {
        norm_path(L, 1, path, sizeof(path));
    } else {
        snprintf(path, sizeof(path), AH_APPS_DIR "/%s", s_app_id);
    }
    DIR *d = opendir(path);
    if (d == NULL) {
        lua_pushnil(L);
        lua_pushfstring(L, "cannot list %s", path);
        return 2;
    }
    lua_createtable(L, 0, 16);
    int idx = 1;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }
        char child[600];
        snprintf(child, sizeof(child), "%s/%s", path, de->d_name);
        struct stat st;
        bool ok = stat(child, &st) == 0;
        lua_createtable(L, 0, 4);
        lua_pushstring(L, de->d_name);
        lua_setfield(L, -2, "name");
        lua_pushinteger(L, ok ? (lua_Integer)st.st_size : 0);
        lua_setfield(L, -2, "size");
        lua_pushboolean(L, ok && S_ISDIR(st.st_mode));
        lua_setfield(L, -2, "is_dir");
        lua_rawseti(L, -2, idx++);
    }
    closedir(d);
    return 1;
}

static int l_file_stat(lua_State *L)
{
    char path[300];
    norm_path(L, 1, path, sizeof(path));
    struct stat st;
    if (stat(path, &st) != 0) {
        lua_pushnil(L);
        lua_pushstring(L, strerror(errno));
        return 2;
    }
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    lua_createtable(L, 0, 3);
    lua_pushstring(L, base);
    lua_setfield(L, -2, "name");
    lua_pushinteger(L, (lua_Integer)st.st_size);
    lua_setfield(L, -2, "size");
    lua_pushboolean(L, S_ISDIR(st.st_mode));
    lua_setfield(L, -2, "is_dir");
    return 1;
}

static int l_file_exists(lua_State *L)
{
    char path[300];
    norm_path(L, 1, path, sizeof(path));
    struct stat st;
    lua_pushboolean(L, stat(path, &st) == 0);
    return 1;
}

static int l_file_getcontents(lua_State *L)
{
    char path[300];
    norm_path(L, 1, path, sizeof(path));
    size_t len = 0;
    char *buf = ah_file_read(path, &len);
    if (buf == NULL) {
        lua_pushnil(L);
        lua_pushfstring(L, "cannot read %s", path);
        return 2;
    }
    lua_pushlstring(L, buf, len);
    free(buf);
    return 1;
}

static int l_file_putcontents(lua_State *L)
{
    char path[300];
    norm_path(L, 1, path, sizeof(path));
    size_t len = 0;
    const char *data = luaL_checklstring(L, 2, &len);
    if (ah_file_write(path, data, len) != ESP_OK) {
        lua_pushnil(L);
        lua_pushfstring(L, "cannot write %s", path);
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int l_file_mkdir(lua_State *L)
{
    char path[300];
    norm_path(L, 1, path, sizeof(path));
    bool ok = ah_mkdir_p(path) == ESP_OK;
    lua_pushboolean(L, ok);
    if (!ok) {
        lua_pushfstring(L, "cannot create %s", path);
        return 2;
    }
    return 1;
}

static int l_file_remove(lua_State *L)
{
    char path[300];
    norm_path(L, 1, path, sizeof(path));
    bool ok = remove(path) == 0;
    lua_pushboolean(L, ok);
    if (!ok) {
        lua_pushfstring(L, "cannot remove %s", path);
        return 2;
    }
    return 1;
}

static int l_file_rmdir(lua_State *L)
{
    char path[300];
    norm_path(L, 1, path, sizeof(path));
    if (strcmp(path, AH_SD_MOUNT) == 0 || strcmp(path, AH_APPS_DIR) == 0) {
        return luaL_error(L, "refusing to remove %s", path);
    }
    bool ok = ah_rm_rf(path) == ESP_OK;
    lua_pushboolean(L, ok);
    if (!ok) {
        lua_pushfstring(L, "cannot remove %s", path);
        return 2;
    }
    return 1;
}

static int l_file_rename(lua_State *L)
{
    char from[300], to[300];
    norm_path(L, 1, from, sizeof(from));
    norm_path(L, 2, to, sizeof(to));
    bool ok = rename(from, to) == 0;
    lua_pushboolean(L, ok);
    if (!ok) {
        lua_pushfstring(L, "cannot rename %s", from);
        return 2;
    }
    return 1;
}

static int l_file_fsinfo(lua_State *L)
{
    uint64_t total = ah_sd_total_bytes();
    uint64_t free_b = ah_sd_free_bytes();
    uint64_t used = total > free_b ? total - free_b : 0;
    lua_pushinteger(L, (lua_Integer)free_b);
    lua_pushinteger(L, (lua_Integer)used);
    lua_pushinteger(L, (lua_Integer)total);
    return 3;
}

static int l_file_open(lua_State *L)
{
    char path[300];
    norm_path(L, 1, path, sizeof(path));
    const char *mode = luaL_optstring(L, 2, "r");
    for (const char *p = mode; *p; p++) {
        if (strchr("rwa+b", *p) == NULL) {
            return luaL_error(L, "bad mode: %s", mode);
        }
    }
    FILE *f = fopen(path, mode);
    if (f == NULL) {
        lua_pushnil(L);
        lua_pushfstring(L, "cannot open %s", path);
        return 2;
    }
    ah_file_ud_t *ud = lua_newuserdatauv(L, sizeof(*ud), 0);
    ud->f = f;
    luaL_setmetatable(L, "ah.file");
    return 1;
}

static ah_file_ud_t *check_file(lua_State *L)
{
    ah_file_ud_t *ud = luaL_checkudata(L, 1, "ah.file");
    if (ud->f == NULL) {
        luaL_error(L, "file closed");
    }
    return ud;
}

static int l_fh_read(lua_State *L)
{
    ah_file_ud_t *ud = check_file(L);
    if (lua_gettop(L) >= 2 && !lua_isnil(L, 2)) {
        lua_Integer n = luaL_checkinteger(L, 2);
        if (n < 0) {
            n = 0;
        }
        char *buf = malloc((size_t)n + 1);
        if (buf == NULL) {
            return luaL_error(L, "out of memory");
        }
        size_t got = fread(buf, 1, (size_t)n, ud->f);
        if (got == 0) {
            free(buf);
            lua_pushnil(L);
            return 1;
        }
        lua_pushlstring(L, buf, got);
        free(buf);
        return 1;
    }
    /* Whole remaining content (capped at 8 MB). */
    size_t cap = 4096, len = 0;
    char *buf = malloc(cap);
    if (buf == NULL) {
        return luaL_error(L, "out of memory");
    }
    for (;;) {
        if (len == cap) {
            if (cap >= 8 * 1024 * 1024) {
                break;
            }
            cap *= 2;
            char *nb = realloc(buf, cap);
            if (nb == NULL) {
                break;
            }
            buf = nb;
        }
        size_t got = fread(buf + len, 1, cap - len, ud->f);
        len += got;
        if (got == 0) {
            break;
        }
    }
    if (len == 0) {
        free(buf);
        lua_pushnil(L);
        return 1;
    }
    lua_pushlstring(L, buf, len);
    free(buf);
    return 1;
}

static int l_fh_readline(lua_State *L)
{
    ah_file_ud_t *ud = check_file(L);
    char line[512];
    if (fgets(line, sizeof(line), ud->f) == NULL) {
        lua_pushnil(L);
        return 1;
    }
    size_t n = strlen(line);
    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
        line[--n] = '\0';
    }
    lua_pushlstring(L, line, n);
    return 1;
}

static int l_fh_write(lua_State *L)
{
    ah_file_ud_t *ud = check_file(L);
    size_t len = 0;
    const char *data = luaL_checklstring(L, 2, &len);
    size_t wrote = fwrite(data, 1, len, ud->f);
    lua_pushboolean(L, wrote == len);
    if (wrote != len) {
        lua_pushstring(L, "write failed");
        return 2;
    }
    return 1;
}

static int l_fh_writeline(lua_State *L)
{
    ah_file_ud_t *ud = check_file(L);
    size_t len = 0;
    const char *data = luaL_optlstring(L, 2, "", &len);
    bool ok = fwrite(data, 1, len, ud->f) == len && fputc('\n', ud->f) != EOF;
    lua_pushboolean(L, ok);
    return 1;
}

static int l_fh_seek(lua_State *L)
{
    ah_file_ud_t *ud = check_file(L);
    const char *whence = luaL_optstring(L, 2, "cur");
    long offset = (long)luaL_optinteger(L, 3, 0);
    int w = SEEK_CUR;
    if (strcmp(whence, "set") == 0) {
        w = SEEK_SET;
    } else if (strcmp(whence, "end") == 0) {
        w = SEEK_END;
    }
    lua_pushinteger(L, (lua_Integer)fseek(ud->f, offset, w));
    return 1;
}

static int l_fh_flush(lua_State *L)
{
    ah_file_ud_t *ud = check_file(L);
    lua_pushboolean(L, fflush(ud->f) == 0);
    return 1;
}

static int l_fh_close(lua_State *L)
{
    ah_file_ud_t *ud = luaL_checkudata(L, 1, "ah.file");
    if (ud->f != NULL) {
        fclose(ud->f);
        ud->f = NULL;
    }
    return 0;
}

static int l_fh_gc(lua_State *L)
{
    ah_file_ud_t *ud = luaL_checkudata(L, 1, "ah.file");
    if (ud->f != NULL) {
        fclose(ud->f);
        ud->f = NULL;
    }
    return 0;
}

/* -------------------------------------------------------------------- http */

#define AH_HTTP_JOBS 4
#define AH_HTTP_MAX_RESP (512 * 1024)
#define AH_HTTP_MAX_HDR (4 * 1024)

typedef struct {
    bool used;
    bool done;
    bool cancelled;
    int gen;
    char method[8];
    char url[320];
    char *body;
    size_t body_len;
    char *headers[8];
    int n_headers;
    int timeout_ms;
    int cb_ref;
    int status;
    char *resp;
    size_t resp_len;
    char *resp_headers;
    size_t resp_headers_len;
} http_job_t;

static http_job_t s_http_jobs[AH_HTTP_JOBS];
static SemaphoreHandle_t s_http_lock;
static QueueHandle_t s_http_q;
static TaskHandle_t s_http_task;

static esp_err_t http_event_cb(esp_http_client_event_t *evt)
{
    http_job_t *job = (http_job_t *)evt->user_data;
    if (job == NULL) {
        return ESP_OK;
    }
    switch (evt->event_id) {
    case HTTP_EVENT_ON_HEADER:
        if (evt->header_key != NULL && evt->header_value != NULL &&
            job->resp_headers_len + 256 < AH_HTTP_MAX_HDR) {
            if (job->resp_headers == NULL) {
                job->resp_headers = malloc(AH_HTTP_MAX_HDR);
                if (job->resp_headers == NULL) {
                    break;
                }
                job->resp_headers[0] = '\0';
            }
            int n = snprintf(job->resp_headers + job->resp_headers_len,
                             AH_HTTP_MAX_HDR - job->resp_headers_len,
                             "%s: %s\r\n", evt->header_key, evt->header_value);
            if (n > 0) {
                job->resp_headers_len += (size_t)n;
            }
        }
        break;
    case HTTP_EVENT_ON_DATA:
        if (evt->data_len > 0 &&
            job->resp_len + (size_t)evt->data_len <= AH_HTTP_MAX_RESP) {
            size_t need = job->resp_len + (size_t)evt->data_len + 1;
            if (job->resp == NULL) {
                job->resp = malloc(need);
            } else {
                char *nb = realloc(job->resp, need);
                if (nb == NULL) {
                    break;
                }
                job->resp = nb;
            }
            if (job->resp != NULL) {
                memcpy(job->resp + job->resp_len, evt->data,
                       (size_t)evt->data_len);
                job->resp_len += (size_t)evt->data_len;
                job->resp[job->resp_len] = '\0';
            }
        }
        break;
    default:
        break;
    }
    return ESP_OK;
}

static esp_http_client_method_t map_method(const char *m)
{
    if (strcasecmp(m, "POST") == 0) {
        return HTTP_METHOD_POST;
    }
    if (strcasecmp(m, "PUT") == 0) {
        return HTTP_METHOD_PUT;
    }
    if (strcasecmp(m, "DELETE") == 0) {
        return HTTP_METHOD_DELETE;
    }
    if (strcasecmp(m, "PATCH") == 0) {
        return HTTP_METHOD_PATCH;
    }
    if (strcasecmp(m, "HEAD") == 0) {
        return HTTP_METHOD_HEAD;
    }
    return HTTP_METHOD_GET;
}

static void http_perform(http_job_t *job)
{
    job->status = -1;
    esp_http_client_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.url = job->url;
    cfg.method = map_method(job->method);
    cfg.timeout_ms = job->timeout_ms > 0 ? job->timeout_ms : 10000;
    cfg.buffer_size = 2048;
    cfg.buffer_size_tx = 1024;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.event_handler = http_event_cb;
    cfg.user_data = job;
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == NULL) {
        return;
    }
    for (int i = 0; i < job->n_headers; i++) {
        char tmp[200];
        snprintf(tmp, sizeof(tmp), "%s", job->headers[i]);
        char *colon = strchr(tmp, ':');
        if (colon == NULL) {
            continue;
        }
        *colon = '\0';
        char *v = colon + 1;
        while (*v == ' ') {
            v++;
        }
        esp_http_client_set_header(client, tmp, v);
    }
    if (job->body != NULL && job->body_len > 0) {
        esp_http_client_set_post_field(client, job->body,
                                       (int)job->body_len);
    }
    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK) {
        job->status = esp_http_client_get_status_code(client);
    }
    esp_http_client_cleanup(client);
}

static void http_worker(void *arg)
{
    (void)arg;
    for (;;) {
        http_job_t *job = NULL;
        if (xQueueReceive(s_http_q, &job, portMAX_DELAY) != pdTRUE ||
            job == NULL) {
            continue;
        }
        http_perform(job);
        xSemaphoreTake(s_http_lock, portMAX_DELAY);
        bool cancelled = job->cancelled;
        if (!cancelled) {
            job->done = true;
        }
        xSemaphoreGive(s_http_lock);
        if (cancelled) {
            /* Owner already gave up on this job; free everything here. */
            free(job->body);
            free(job->resp);
            free(job->resp_headers);
            for (int i = 0; i < job->n_headers; i++) {
                free(job->headers[i]);
            }
            int gen = job->gen;
            memset(job, 0, sizeof(*job));
            job->gen = gen + 1;
        }
    }
}

static void push_headers_table(lua_State *L, const char *raw)
{
    lua_createtable(L, 0, 8);
    if (raw == NULL) {
        return;
    }
    char *copy = strdup(raw);
    if (copy == NULL) {
        return;
    }
    char *save = NULL;
    for (char *line = strtok_r(copy, "\r\n", &save); line != NULL;
         line = strtok_r(NULL, "\r\n", &save)) {
        char *colon = strchr(line, ':');
        if (colon == NULL) {
            continue;
        }
        *colon = '\0';
        char *v = colon + 1;
        while (*v == ' ') {
            v++;
        }
        lua_pushstring(L, v);
        lua_setfield(L, -2, line);
    }
    free(copy);
}

static bool read_http_options(lua_State *L, int idx, http_job_t *job)
{
    if (!lua_istable(L, idx)) {
        return true;
    }
    idx = lua_absindex(L, idx);
    lua_getfield(L, idx, "timeout");
    if (lua_isinteger(L, -1)) {
        job->timeout_ms = (int)lua_tointeger(L, -1);
    }
    lua_pop(L, 1);
    lua_getfield(L, idx, "headers");
    if (lua_istable(L, -1)) {
        int hidx = lua_gettop(L);
        lua_pushnil(L);
        while (lua_next(L, hidx) != 0 && job->n_headers < 8) {
            if (lua_isstring(L, -2) && lua_isstring(L, -1)) {
                const char *k = lua_tostring(L, -2);
                const char *v = lua_tostring(L, -1);
                char tmp[200];
                snprintf(tmp, sizeof(tmp), "%s: %s", k, v);
                job->headers[job->n_headers++] = strdup(tmp);
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return true;
}

static void free_http_job(http_job_t *job)
{
    free(job->body);
    free(job->resp);
    free(job->resp_headers);
    for (int i = 0; i < job->n_headers; i++) {
        free(job->headers[i]);
    }
    int gen = job->gen;
    memset(job, 0, sizeof(*job));
    job->gen = gen;
}

/* Shared implementation for http.request / get / post / put / delete.
 * Signature: request(url, method, options?, body?, callback?) */
static int l_http_request(lua_State *L)
{
    const char *url = luaL_checkstring(L, 1);
    const char *method = luaL_optstring(L, 2, "GET");
    int opts_idx = 3;
    if (lua_isnoneornil(L, 3)) {
        opts_idx = 0;
    } else if (!lua_istable(L, 3)) {
        /* post(url, nil, body) style: no options table */
        opts_idx = 0;
    }
    int body_idx = 4;
    int cb_idx = 5;
    bool has_cb = lua_isfunction(L, cb_idx);
    /* Accept callback in the body position for GET-like calls. */
    if (!has_cb && lua_isfunction(L, body_idx)) {
        cb_idx = body_idx;
        body_idx = 0;
        has_cb = true;
    }

    size_t body_len = 0;
    const char *body = NULL;
    if (body_idx != 0 && lua_isstring(L, body_idx)) {
        body = lua_tolstring(L, body_idx, &body_len);
    }

    if (!has_cb) {
        http_job_t job;
        memset(&job, 0, sizeof(job));
        snprintf(job.method, sizeof(job.method), "%s", method);
        snprintf(job.url, sizeof(job.url), "%s", url);
        job.timeout_ms = 10000;
        if (body != NULL && body_len > 0) {
            job.body = malloc(body_len + 1);
            if (job.body != NULL) {
                memcpy(job.body, body, body_len);
                job.body[body_len] = '\0';
                job.body_len = body_len;
            }
        }
        if (opts_idx != 0) {
            read_http_options(L, opts_idx, &job);
        }
        http_perform(&job);
        if (job.status < 0) {
            free_http_job(&job);
            lua_pushnil(L);
            lua_pushstring(L, "request failed");
            return 2;
        }
        lua_pushinteger(L, job.status);
        if (job.resp != NULL) {
            lua_pushlstring(L, job.resp, job.resp_len);
        } else {
            lua_pushstring(L, "");
        }
        push_headers_table(L, job.resp_headers);
        free_http_job(&job);
        return 3;
    }

    /* Asynchronous: queue a job and call the callback from the app loop. */
    if (s_http_lock == NULL) {
        s_http_lock = xSemaphoreCreateMutex();
    }
    if (s_http_q == NULL) {
        s_http_q = xQueueCreate(AH_HTTP_JOBS, sizeof(http_job_t *));
    }
    if (s_http_task == NULL && s_http_q != NULL) {
        xTaskCreatePinnedToCore(http_worker, "ah_http", 8192, NULL, 3,
                                &s_http_task, 0);
    }
    if (s_http_q == NULL || s_http_task == NULL) {
        lua_pushnil(L);
        lua_pushstring(L, "http worker unavailable");
        return 2;
    }
    xSemaphoreTake(s_http_lock, portMAX_DELAY);
    http_job_t *job = NULL;
    for (int i = 0; i < AH_HTTP_JOBS; i++) {
        if (!s_http_jobs[i].used) {
            job = &s_http_jobs[i];
            break;
        }
    }
    if (job == NULL) {
        xSemaphoreGive(s_http_lock);
        lua_pushnil(L);
        lua_pushstring(L, "too many pending http requests");
        return 2;
    }
    int gen = job->gen;
    memset(job, 0, sizeof(*job));
    job->used = true;
    job->gen = gen;
    snprintf(job->method, sizeof(job->method), "%s", method);
    snprintf(job->url, sizeof(job->url), "%s", url);
    job->timeout_ms = 10000;
    if (body != NULL && body_len > 0) {
        job->body = malloc(body_len + 1);
        if (job->body != NULL) {
            memcpy(job->body, body, body_len);
            job->body[body_len] = '\0';
            job->body_len = body_len;
        }
    }
    if (opts_idx != 0) {
        read_http_options(L, opts_idx, job);
    }
    lua_pushvalue(L, cb_idx);
    job->cb_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    http_job_t *jptr = job;
    xSemaphoreGive(s_http_lock);
    if (xQueueSend(s_http_q, &jptr, pdMS_TO_TICKS(100)) != pdTRUE) {
        xSemaphoreTake(s_http_lock, portMAX_DELAY);
        if (job->cb_ref != LUA_NOREF) {
            luaL_unref(L, LUA_REGISTRYINDEX, job->cb_ref);
        }
        free_http_job(job);
        job->gen++;
        xSemaphoreGive(s_http_lock);
        lua_pushnil(L);
        lua_pushstring(L, "http queue full");
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int l_http_get(lua_State *L)
{
    /* http.get(url, options?, callback?) -> request(url, "GET", options, nil, callback) */
    int n = lua_gettop(L);
    lua_pushcfunction(L, l_http_request);
    lua_pushvalue(L, 1);
    lua_pushstring(L, "GET");
    if (n >= 2 && lua_istable(L, 2)) {
        lua_pushvalue(L, 2);
    } else {
        lua_pushnil(L);
    }
    lua_pushnil(L);
    if (n >= 3 && lua_isfunction(L, 3)) {
        lua_pushvalue(L, 3);
    } else if (n >= 2 && lua_isfunction(L, 2)) {
        lua_pushvalue(L, 2);
    } else {
        lua_pushnil(L);
    }
    lua_call(L, 5, LUA_MULTRET);
    return lua_gettop(L) - n;
}

static int l_http_post_common(lua_State *L, const char *method, bool has_body)
{
    int n = lua_gettop(L);
    lua_pushcfunction(L, l_http_request);
    lua_pushvalue(L, 1);       /* url */
    lua_pushstring(L, method); /* method */
    if (n >= 2) {
        lua_pushvalue(L, 2); /* options */
    } else {
        lua_pushnil(L);
    }
    if (has_body && n >= 3) {
        lua_pushvalue(L, 3); /* body */
    } else {
        lua_pushnil(L);
    }
    if (n >= 4) {
        lua_pushvalue(L, 4); /* callback */
    } else if (n >= 3 && lua_isfunction(L, 3)) {
        lua_pushvalue(L, 3);
    } else {
        lua_pushnil(L);
    }
    lua_call(L, 5, LUA_MULTRET);
    return lua_gettop(L) - n;
}

static int l_http_post(lua_State *L)
{
    return l_http_post_common(L, "POST", true);
}
static int l_http_put(lua_State *L)
{
    return l_http_post_common(L, "PUT", true);
}
static int l_http_delete(lua_State *L)
{
    return l_http_post_common(L, "DELETE", true);
}

void ah_lua_libs_dispatch_http(lua_State *L, int slot, int gen, int status)
{
    (void)status;
    if (slot < 0 || slot >= AH_HTTP_JOBS || s_http_lock == NULL) {
        return;
    }
    http_job_t *job = &s_http_jobs[slot];
    xSemaphoreTake(s_http_lock, portMAX_DELAY);
    if (!job->used || !job->done || job->gen != gen) {
        xSemaphoreGive(s_http_lock);
        return;
    }
    int cb_ref = job->cb_ref;
    int code = job->status;
    char *resp = job->resp;
    size_t resp_len = job->resp_len;
    char *hdrs = job->resp_headers;
    job->resp = NULL;
    job->resp_headers = NULL;
    job->resp_len = 0;
    job->cb_ref = LUA_NOREF;
    free_http_job(job);
    job->gen++;
    xSemaphoreGive(s_http_lock);

    if (cb_ref != LUA_NOREF) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, cb_ref);
        luaL_unref(L, LUA_REGISTRYINDEX, cb_ref);
        if (code < 0) {
            lua_pushnil(L);
            lua_pushstring(L, "request failed");
        } else {
            lua_pushinteger(L, code);
            if (resp != NULL) {
                lua_pushlstring(L, resp, resp_len);
            } else {
                lua_pushstring(L, "");
            }
            push_headers_table(L, hdrs);
        }
        int nargs = (code < 0) ? 2 : 3;
        if (lua_pcall(L, nargs, 0, 0) != LUA_OK) {
            const char *msg = lua_tostring(L, -1);
            if (!ah_lua_stop_requested()) {
                ah_log_printf('E', "[%s] http callback error: %s", s_app_id,
                              msg ? msg : "?");
            }
            lua_pop(L, 1);
        }
    }
    free(resp);
    free(hdrs);
}

static void poll_http_jobs(lua_State *L)
{
    if (s_http_lock == NULL) {
        return;
    }
    for (int i = 0; i < AH_HTTP_JOBS; i++) {
        http_job_t *job = &s_http_jobs[i];
        xSemaphoreTake(s_http_lock, portMAX_DELAY);
        bool ready = job->used && job->done;
        int gen = job->gen;
        xSemaphoreGive(s_http_lock);
        if (ready) {
            ah_lua_libs_dispatch_http(L, i, gen, 0);
            if (ah_lua_stop_requested()) {
                break;
            }
        }
    }
}

/* ------------------------------------------------------------------- sjson */

static cJSON *lua_to_json(lua_State *L, int idx, int depth);

static bool table_is_array(lua_State *L, int idx, lua_Integer rawlen)
{
    if (rawlen == 0) {
        return false;
    }
    lua_Integer count = 0;
    bool ok = true;
    lua_pushnil(L);
    while (lua_next(L, idx)) {
        count++;
        if (!lua_isinteger(L, -2)) {
            ok = false;
        } else {
            lua_Integer k = lua_tointeger(L, -2);
            if (k < 1 || k > rawlen) {
                ok = false;
            }
        }
        lua_pop(L, 1);
        if (!ok) {
            break;
        }
    }
    return ok && count == rawlen;
}

static cJSON *lua_to_json(lua_State *L, int idx, int depth)
{
    if (depth > 32) {
        return NULL;
    }
    idx = lua_absindex(L, idx);
    switch (lua_type(L, idx)) {
    case LUA_TNIL:
        return cJSON_CreateNull();
    case LUA_TBOOLEAN:
        return cJSON_CreateBool(lua_toboolean(L, idx));
    case LUA_TNUMBER:
        return cJSON_CreateNumber(lua_tonumber(L, idx));
    case LUA_TSTRING: {
        size_t n = 0;
        const char *s = lua_tolstring(L, idx, &n);
        return cJSON_CreateString(s);
    }
    case LUA_TTABLE: {
        lua_Integer rawlen = (lua_Integer)lua_rawlen(L, idx);
        if (table_is_array(L, idx, rawlen)) {
            cJSON *arr = cJSON_CreateArray();
            if (arr == NULL) {
                return NULL;
            }
            for (lua_Integer i = 1; i <= rawlen; i++) {
                lua_rawgeti(L, idx, i);
                cJSON *v = lua_to_json(L, -1, depth + 1);
                lua_pop(L, 1);
                cJSON_AddItemToArray(arr, v != NULL ? v : cJSON_CreateNull());
            }
            return arr;
        }
        cJSON *obj = cJSON_CreateObject();
        if (obj == NULL) {
            return NULL;
        }
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            char key[64];
            if (lua_type(L, -2) == LUA_TSTRING) {
                snprintf(key, sizeof(key), "%s", lua_tostring(L, -2));
            } else if (lua_isinteger(L, -2)) {
                snprintf(key, sizeof(key), "%lld",
                         (long long)lua_tointeger(L, -2));
            } else {
                lua_pop(L, 1);
                continue;
            }
            cJSON *v = lua_to_json(L, -1, depth + 1);
            lua_pop(L, 1);
            cJSON_AddItemToObject(obj, key,
                                  v != NULL ? v : cJSON_CreateNull());
        }
        return obj;
    }
    default:
        return cJSON_CreateNull();
    }
}

static void json_to_lua(lua_State *L, const cJSON *item, int depth)
{
    if (depth > 32 || item == NULL) {
        lua_pushnil(L);
        return;
    }
    if (cJSON_IsNull(item)) {
        lua_pushnil(L);
    } else if (cJSON_IsBool(item)) {
        lua_pushboolean(L, cJSON_IsTrue(item));
    } else if (cJSON_IsNumber(item)) {
        double d = item->valuedouble;
        lua_Integer i = (lua_Integer)d;
        if ((double)i == d) {
            lua_pushinteger(L, i);
        } else {
            lua_pushnumber(L, d);
        }
    } else if (cJSON_IsString(item)) {
        lua_pushstring(L, item->valuestring != NULL ? item->valuestring : "");
    } else if (cJSON_IsArray(item)) {
        int n = cJSON_GetArraySize(item);
        lua_createtable(L, n, 0);
        int i = 1;
        const cJSON *c = NULL;
        cJSON_ArrayForEach(c, item)
        {
            json_to_lua(L, c, depth + 1);
            lua_rawseti(L, -2, i++);
        }
    } else if (cJSON_IsObject(item)) {
        lua_createtable(L, 0, cJSON_GetArraySize(item));
        const cJSON *c = NULL;
        cJSON_ArrayForEach(c, item)
        {
            if (c->string != NULL) {
                lua_pushstring(L, c->string);
                json_to_lua(L, c, depth + 1);
                lua_settable(L, -3);
            }
        }
    } else {
        lua_pushnil(L);
    }
}

static int l_sjson_encode(lua_State *L)
{
    luaL_checkany(L, 1);
    cJSON *j = lua_to_json(L, 1, 0);
    if (j == NULL) {
        lua_pushnil(L);
        lua_pushstring(L, "encode failed");
        return 2;
    }
    char *s = cJSON_PrintUnformatted(j);
    cJSON_Delete(j);
    if (s == NULL) {
        lua_pushnil(L);
        lua_pushstring(L, "out of memory");
        return 2;
    }
    lua_pushstring(L, s);
    free(s);
    return 1;
}

static int l_sjson_decode(lua_State *L)
{
    size_t len = 0;
    const char *text = luaL_checklstring(L, 1, &len);
    cJSON *j = cJSON_ParseWithLength(text, len);
    if (j == NULL) {
        lua_pushnil(L);
        lua_pushstring(L, "invalid json");
        return 2;
    }
    json_to_lua(L, j, 0);
    cJSON_Delete(j);
    return 1;
}

/* -------------------------------------------------------------------- log */

static int l_log_common(lua_State *L, char level)
{
    int n = lua_gettop(L);
    char line[AH_LOG_LINE_MAX];
    size_t pos = 0;
    line[0] = '\0';
    for (int i = 1; i <= n; i++) {
        size_t len = 0;
        const char *s = luaL_tolstring(L, i, &len);
        if (pos + len + 2 >= sizeof(line)) {
            len = sizeof(line) - pos - 2;
        }
        memcpy(line + pos, s, len);
        pos += len;
        line[pos] = '\0';
        lua_pop(L, 1);
    }
    ah_log_printf(level, "[%s] %s", s_app_id, line);
    return 0;
}

static int l_log_info(lua_State *L) { return l_log_common(L, 'I'); }
static int l_log_warn(lua_State *L) { return l_log_common(L, 'W'); }
static int l_log_error(lua_State *L) { return l_log_common(L, 'E'); }

/* --------------------------------------------------------------- wifi shim */

static int l_wifi_getip(lua_State *L)
{
    ah_net_info_t info;
    ah_net_get_info(&info);
    if (info.ip[0] == '\0') {
        lua_pushnil(L);
        return 1;
    }
    lua_pushstring(L, info.ip);
    lua_pushstring(L, info.netmask);
    lua_pushstring(L, info.gw);
    return 3;
}

/* ------------------------------------------------------------------ register */

void ah_lua_libs_reset(void)
{
    for (int i = 0; i < AH_MAX_TIMERS; i++) {
        memset(&s_timers[i], 0, sizeof(s_timers[i]));
        s_timers[i].fn_ref = LUA_NOREF;
        s_timers[i].ud_ref = LUA_NOREF;
    }
    for (int i = 0; i < AH_KEY_COUNT; i++) {
        s_key_refs[i] = LUA_NOREF;
    }
    s_key_any_ref = LUA_NOREF;
    if (s_http_lock != NULL) {
        xSemaphoreTake(s_http_lock, portMAX_DELAY);
        for (int i = 0; i < AH_HTTP_JOBS; i++) {
            http_job_t *job = &s_http_jobs[i];
            if (job->used && !job->done) {
                job->cancelled = true;
                job->cb_ref = LUA_NOREF;
                /* Worker frees the job when it finishes. */
            } else if (job->used) {
                free_http_job(job);
                job->gen++;
            }
        }
        xSemaphoreGive(s_http_lock);
    }
}

void ah_lua_libs_run_timers(lua_State *L)
{
    run_timers(L);
    if (L != NULL && !ah_lua_stop_requested()) {
        poll_http_jobs(L);
    }
}

void ah_lua_libs_register(lua_State *L, const char *app_id,
                          const char *app_dir)
{
    snprintf(s_app_id, sizeof(s_app_id), "%s", app_id != NULL ? app_id : "");
    snprintf(s_app_dir, sizeof(s_app_dir), "%s",
             app_dir != NULL ? app_dir : "");

    /* print */
    lua_pushcfunction(L, l_print);
    lua_setglobal(L, "print");

    /* metatables */
    static const luaL_Reg timer_methods[] = {
        {"alarm", l_timer_alarm},
        {"stop", l_timer_stop},
        {"unregister", l_timer_unregister},
        {NULL, NULL},
    };
    luaL_newmetatable(L, "ah.timer");
    luaL_setfuncs(L, timer_methods, 0);
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);

    static const luaL_Reg file_methods[] = {
        {"read", l_fh_read},
        {"readline", l_fh_readline},
        {"write", l_fh_write},
        {"writeline", l_fh_writeline},
        {"seek", l_fh_seek},
        {"flush", l_fh_flush},
        {"close", l_fh_close},
        {NULL, NULL},
    };
    luaL_newmetatable(L, "ah.file");
    luaL_setfuncs(L, file_methods, 0);
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, l_fh_gc);
    lua_setfield(L, -2, "__gc");
    lua_pop(L, 1);

    /* tmr */
    static const luaL_Reg tmr_funcs[] = {
        {"create", l_tmr_create},
        {"delay", l_tmr_delay},
        {NULL, NULL},
    };
    luaL_newlib(L, tmr_funcs);
    lua_pushinteger(L, 0);
    lua_setfield(L, -2, "ALARM_SINGLE");
    lua_pushinteger(L, 1);
    lua_setfield(L, -2, "ALARM_AUTO");
    lua_setglobal(L, "tmr");

    /* key */
    static const luaL_Reg key_funcs[] = {
        {"on", l_key_on},
        {"off", l_key_off},
        {NULL, NULL},
    };
    luaL_newlib(L, key_funcs);
    lua_pushinteger(L, 0);
    lua_setfield(L, -2, "HOME");
    lua_pushinteger(L, 1);
    lua_setfield(L, -2, "LEFT");
    lua_pushinteger(L, 2);
    lua_setfield(L, -2, "RIGHT");
    lua_pushinteger(L, 3);
    lua_setfield(L, -2, "UP");
    lua_pushinteger(L, 4);
    lua_setfield(L, -2, "DOWN");
    lua_pushinteger(L, 0);
    lua_setfield(L, -2, "SHORT");
    lua_pushinteger(L, 1);
    lua_setfield(L, -2, "LONG_START");
    lua_pushinteger(L, 2);
    lua_setfield(L, -2, "LONG_REPEAT");
    lua_pushinteger(L, 3);
    lua_setfield(L, -2, "LONG_END");
    lua_setglobal(L, "key");

    /* app */
    static const luaL_Reg app_funcs[] = {
        {"exit", l_app_exit},
        {"exiting", l_app_exiting},
        {"list", l_app_list},
        {"current", l_app_current},
        {"launch", l_app_launch},
        {"rescan", l_app_rescan},
        {"route_base", l_app_route_base},
        {NULL, NULL},
    };
    luaL_newlib(L, app_funcs);
    lua_setglobal(L, "app");

    /* file */
    static const luaL_Reg file_funcs[] = {
        {"listdir", l_file_listdir},
        {"stat", l_file_stat},
        {"exists", l_file_exists},
        {"getcontents", l_file_getcontents},
        {"putcontents", l_file_putcontents},
        {"mkdir", l_file_mkdir},
        {"remove", l_file_remove},
        {"rmdir", l_file_rmdir},
        {"rename", l_file_rename},
        {"fsinfo", l_file_fsinfo},
        {"open", l_file_open},
        {NULL, NULL},
    };
    luaL_newlib(L, file_funcs);
    lua_setglobal(L, "file");

    /* sys */
    static const luaL_Reg sys_funcs[] = {
        {"version", l_sys_version},
        {"getip", l_sys_getip},
        {"info", l_sys_info},
        {"setbrightness", l_sys_setbrightness},
        {"getbrightness", l_sys_getbrightness},
        {"millis", l_sys_millis},
        {"time", l_sys_time},
        {"localtime", l_sys_localtime},
        {"delay", l_sys_delay},
        {"reboot", l_sys_reboot},
        {"heap", l_sys_heap},
        {"sdcard", l_sys_sdcard},
        {NULL, NULL},
    };
    luaL_newlib(L, sys_funcs);
    lua_setglobal(L, "sys");

    /* wifi (wired Ethernet shim for holocubic-style apps) */
    lua_newtable(L);
    lua_newtable(L);
    lua_pushcfunction(L, l_wifi_getip);
    lua_setfield(L, -2, "getip");
    lua_setfield(L, -2, "sta");
    lua_setglobal(L, "wifi");

    /* http */
    static const luaL_Reg http_funcs[] = {
        {"request", l_http_request},
        {"get", l_http_get},
        {"post", l_http_post},
        {"put", l_http_put},
        {"delete", l_http_delete},
        {NULL, NULL},
    };
    luaL_newlib(L, http_funcs);
    lua_setglobal(L, "http");

    /* sjson */
    static const luaL_Reg sjson_funcs[] = {
        {"encode", l_sjson_encode},
        {"decode", l_sjson_decode},
        {NULL, NULL},
    };
    luaL_newlib(L, sjson_funcs);
    lua_setglobal(L, "sjson");

    /* log */
    static const luaL_Reg log_funcs[] = {
        {"info", l_log_info},
        {"warn", l_log_warn},
        {"error", l_log_error},
        {NULL, NULL},
    };
    luaL_newlib(L, log_funcs);
    lua_setglobal(L, "log");

    ESP_LOGI(TAG, "lua libs registered for %s", s_app_id);
}
