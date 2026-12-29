#include "ah_lua.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ah_apps.h"
#include "ah_config.h"
#include "ah_log.h"
#include "ah_lua_int.h"
#include "ah_sd.h"
#include "ah_ui.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"

static const char *TAG = "AH-LUA";

typedef struct {
    int type;
    char id[AH_MAX_ID];
} ah_cmd_t;

enum { CMD_LAUNCH = 1, CMD_STOP = 2 };

typedef struct {
    int kind;
    int a;
    int b;
    int c;
} ah_evt_t;

static struct {
    lua_State *L;
    char app_id[AH_MAX_ID];
    char app_dir[160];
    TaskHandle_t task;
    QueueHandle_t cmd_q;
    QueueHandle_t evt_q;
    volatile bool stop_req;
    volatile bool running;
    portMUX_TYPE lock;
    uint32_t last_gc_ms;
} s_rt = {
    .lock = portMUX_INITIALIZER_UNLOCKED,
};

bool ah_lua_post_event(int kind, int a, int b, int c)
{
    if (s_rt.evt_q == NULL) {
        return false;
    }
    ah_evt_t ev = {.kind = kind, .a = a, .b = b, .c = c};
    return xQueueSend(s_rt.evt_q, &ev, 0) == pdTRUE;
}

bool ah_lua_stop_requested(void) { return s_rt.stop_req; }

void ah_lua_request_stop(void) { s_rt.stop_req = true; }

bool ah_lua_running(void) { return s_rt.running; }

void ah_lua_current(char *out, size_t out_len)
{
    if (out == NULL || out_len == 0) {
        return;
    }
    portENTER_CRITICAL(&s_rt.lock);
    snprintf(out, out_len, "%s", s_rt.app_id);
    portEXIT_CRITICAL(&s_rt.lock);
}

bool ah_lua_launch(const char *id)
{
    if (id == NULL || s_rt.cmd_q == NULL) {
        return false;
    }
    ah_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = CMD_LAUNCH;
    snprintf(cmd.id, sizeof(cmd.id), "%s", id);
    if (xQueueSend(s_rt.cmd_q, &cmd, pdMS_TO_TICKS(200)) != pdTRUE) {
        return false;
    }
    if (s_rt.running) {
        /* Break out of a long-running Lua loop so the command is handled. */
        s_rt.stop_req = true;
    }
    return true;
}

void ah_lua_stop(void)
{
    if (s_rt.cmd_q == NULL) {
        return;
    }
    if (s_rt.running) {
        s_rt.stop_req = true;
    }
    ah_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = CMD_STOP;
    (void)xQueueSend(s_rt.cmd_q, &cmd, 0);
}

void ah_lua_post_home(void)
{
    /* key.HOME = 0, key.SHORT = 0 */
    (void)ah_lua_post_event(AH_EVT_KEY, 0, 0, 0);
}

static void instr_hook(lua_State *L, lua_Debug *ar)
{
    (void)ar;
    if (s_rt.stop_req) {
        luaL_error(L, "app stopped");
    }
}

static int traceback(lua_State *L)
{
    const char *msg = lua_tostring(L, 1);
    if (msg == NULL) {
        msg = "(error object is not a string)";
    }
    luaL_traceback(L, L, msg, 1);
    return 1;
}

static void open_libs(lua_State *L)
{
    static const luaL_Reg libs[] = {
        {"_G", luaopen_base},
        {"table", luaopen_table},
        {"string", luaopen_string},
        {"math", luaopen_math},
        {"utf8", luaopen_utf8},
        {"coroutine", luaopen_coroutine},
    };
    for (size_t i = 0; i < sizeof(libs) / sizeof(libs[0]); i++) {
        luaL_requiref(L, libs[i].name, libs[i].func, 1);
        lua_pop(L, 1);
    }
}

static void stop_current(void)
{
    s_rt.running = false;
    if (s_rt.L != NULL) {
        lua_close(s_rt.L);
        s_rt.L = NULL;
    }
    ah_lua_libs_reset();
    if (s_rt.evt_q != NULL) {
        xQueueReset(s_rt.evt_q);
    }
    s_rt.stop_req = false;
    portENTER_CRITICAL(&s_rt.lock);
    s_rt.app_id[0] = '\0';
    s_rt.app_dir[0] = '\0';
    portEXIT_CRITICAL(&s_rt.lock);
    ah_ui_app_end();
}

static void log_lua_error(const char *what, const char *msg)
{
    if (s_rt.stop_req) {
        return; /* caused by a launch/stop request */
    }
    ah_log_printf('E', "[%s] %s: %s", s_rt.app_id, what,
                  msg != NULL ? msg : "unknown error");
}

static bool start_app(const char *id)
{
    ah_app_t app;
    if (!ah_apps_find(id, &app)) {
        ah_log_printf('E', "launch: app '%s' not found", id);
        return false;
    }
    ah_lua_libs_reset();
    xQueueReset(s_rt.evt_q);
    s_rt.stop_req = false;
    portENTER_CRITICAL(&s_rt.lock);
    snprintf(s_rt.app_id, sizeof(s_rt.app_id), "%s", app.id);
    snprintf(s_rt.app_dir, sizeof(s_rt.app_dir), AH_APPS_DIR "/%s", app.id);
    portEXIT_CRITICAL(&s_rt.lock);

    ah_ui_app_begin(app.name);

    lua_State *L = luaL_newstate();
    if (L == NULL) {
        ah_log_printf('E', "[%s] luaL_newstate failed", app.id);
        ah_ui_set_error("Lua VM out of memory");
        stop_current();
        return false;
    }
    s_rt.L = L;
    open_libs(L);
    ah_lua_libs_register(L, app.id, s_rt.app_dir);
    ah_lua_lvgl_register(L, app.id);
    lua_sethook(L, instr_hook, LUA_MASKCOUNT, 200000);

    char path[400];
    snprintf(path, sizeof(path), "%s/%s", s_rt.app_dir, app.entry);
    size_t len = 0;
    char *src = ah_file_read(path, &len);
    if (src == NULL) {
        ah_log_printf('E', "[%s] cannot read %s", app.id, path);
        ah_ui_set_error("Cannot read entry script");
        stop_current();
        return false;
    }
    int base = lua_gettop(L);
    lua_pushcfunction(L, traceback);
    int msgh = lua_gettop(L);
    int rc = luaL_loadbufferx(L, src, len, path, "t");
    free(src);
    if (rc == LUA_OK) {
        rc = lua_pcall(L, 0, 0, msgh);
    }
    if (rc != LUA_OK) {
        const char *msg = lua_tostring(L, -1);
        char errbuf[AH_LOG_LINE_MAX];
        snprintf(errbuf, sizeof(errbuf), "%s", msg != NULL ? msg : "?");
        lua_settop(L, base);
        ah_log_printf('E', "[%s] start failed: %s", app.id, errbuf);
        ah_ui_set_error(errbuf);
        stop_current();
        return false;
    }
    lua_settop(L, base);
    s_rt.running = true;
    s_rt.last_gc_ms = (uint32_t)(esp_timer_get_time() / 1000);
    ah_log_printf('I', "[%s] started - %s %s", app.id, app.name,
                  app.version);
    return true;
}

static void dispatch_event(const ah_evt_t *ev)
{
    lua_State *L = s_rt.L;
    if (L == NULL) {
        return;
    }
    switch (ev->kind) {
    case AH_EVT_LV: {
        if (lua_checkstack(L, 4) == 0) {
            return;
        }
        lua_rawgeti(L, LUA_REGISTRYINDEX, ev->a);
        if (!lua_isfunction(L, -1)) {
            lua_pop(L, 1);
            return;
        }
        lua_pushinteger(L, ev->b);
        if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
            const char *msg = lua_tostring(L, -1);
            log_lua_error("event error", msg);
            lua_pop(L, 1);
        }
        break;
    }
    case AH_EVT_KEY:
        if (!ah_lua_libs_dispatch_key(L, ev->a, ev->b)) {
            /* No handler registered: HOME returns to the launcher. */
            s_rt.stop_req = true;
        }
        break;
    case AH_EVT_HTTP:
        ah_lua_libs_dispatch_http(L, ev->a, ev->b, ev->c);
        break;
    default:
        break;
    }
}

static void app_task(void *arg)
{
    (void)arg;
    for (;;) {
        ah_cmd_t cmd;
        if (xQueueReceive(s_rt.cmd_q, &cmd, pdMS_TO_TICKS(5)) == pdTRUE) {
            if (cmd.type == CMD_LAUNCH) {
                if (s_rt.L != NULL) {
                    stop_current();
                }
                start_app(cmd.id);
                continue;
            }
            if (cmd.type == CMD_STOP) {
                if (s_rt.L != NULL) {
                    stop_current();
                }
                continue;
            }
        }
        if (s_rt.L == NULL) {
            continue;
        }
        ah_evt_t ev;
        int budget = 16;
        while (budget-- > 0 && xQueueReceive(s_rt.evt_q, &ev, 0) == pdTRUE) {
            dispatch_event(&ev);
            if (s_rt.stop_req || s_rt.L == NULL) {
                break;
            }
        }
        if (s_rt.L == NULL) {
            continue;
        }
        if (s_rt.stop_req) {
            stop_current();
            continue;
        }
        ah_lua_libs_run_timers(s_rt.L);
        if (s_rt.L == NULL) {
            continue;
        }
        if (s_rt.stop_req) {
            stop_current();
            continue;
        }
        uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
        if (now - s_rt.last_gc_ms > 2000) {
            s_rt.last_gc_ms = now;
            lua_gc(s_rt.L, LUA_GCSTEP, 10);
        }
    }
}

void ah_lua_init(void)
{
    if (s_rt.task != NULL) {
        return;
    }
    s_rt.cmd_q = xQueueCreate(8, sizeof(ah_cmd_t));
    s_rt.evt_q = xQueueCreate(32, sizeof(ah_evt_t));
    if (s_rt.cmd_q == NULL || s_rt.evt_q == NULL) {
        ESP_LOGE(TAG, "queue allocation failed");
        return;
    }
    if (xTaskCreatePinnedToCore(app_task, "ah_app", 24576, NULL, 5,
                                &s_rt.task, 0) != pdPASS) {
        ESP_LOGE(TAG, "app task creation failed");
    }
}
