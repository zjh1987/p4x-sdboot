#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ah_config.h"

typedef struct {
    char id[AH_MAX_ID];
    char name[64];
    char version[24];
    char description[128];
    char entry[48];
    char icon[48];
    char kind[16];
    char category[16];
    bool has_icon;
    uint32_t size_bytes;
    int file_count;
} ah_app_t;

void ah_apps_init(void);
/* Rescan /sdcard/apps.  Returns the number of valid apps found. */
int ah_apps_scan(void);
int ah_apps_count(void);
bool ah_apps_get(int index, ah_app_t *out);
bool ah_apps_find(const char *id, ah_app_t *out);
bool ah_apps_valid_id(const char *id);

/* Create /sdcard/apps/<id>/app.info + main.lua template.  Fails if the app
 * already exists. */
bool ah_apps_create(const char *id, const char *name, char *err, size_t errlen);
/* Create the devrun app skeleton when missing (used by the code editor). */
void ah_apps_ensure_devrun(void);
/* Default entry source for new apps. */
const char *ah_apps_template_lua(void);
