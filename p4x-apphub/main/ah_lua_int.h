#pragma once

#include <stdbool.h>

#include "lauxlib.h"
#include "lua.h"

/* Event kinds delivered to the app task loop. */
typedef enum {
    AH_EVT_LV = 1,  /* a = Lua registry ref, b = LVGL event code */
    AH_EVT_KEY = 2, /* a = key code, b = key event type */
    AH_EVT_HTTP = 3 /* a = job slot, b = generation, c = status */
} ah_evt_kind_t;

/* Implemented in ah_lua.c, used by the binding modules. */
bool ah_lua_post_event(int kind, int a, int b, int c);
bool ah_lua_stop_requested(void);
void ah_lua_request_stop(void);

/* Implemented in ah_lua_libs.c. */
void ah_lua_libs_register(lua_State *L, const char *app_id, const char *app_dir);
void ah_lua_libs_reset(void);
void ah_lua_libs_run_timers(lua_State *L);
bool ah_lua_libs_dispatch_key(lua_State *L, int code, int evt);
void ah_lua_libs_dispatch_http(lua_State *L, int slot, int gen, int status);

/* Implemented in ah_lua_lvgl.c. */
void ah_lua_lvgl_register(lua_State *L, const char *app_id);
