#pragma once

#include <stdbool.h>
#include <stddef.h>

/* App controller: runs one Lua app at a time on a dedicated task. */
void ah_lua_init(void);
/* Request launching /sdcard/apps/<id>.  Returns false if the command queue
 * rejected the request (e.g. app not found is checked by the worker and
 * reported through the log). */
bool ah_lua_launch(const char *id);
void ah_lua_stop(void);
/* Deliver a HOME short-press to the running app (the overlay button). */
void ah_lua_post_home(void);
bool ah_lua_running(void);
/* Copy the id of the running (or last started) app; empty when idle. */
void ah_lua_current(char *out, size_t out_len);
