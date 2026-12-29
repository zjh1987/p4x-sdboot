#pragma once

/* P4X AppHub - SD-card Lua app platform with a browser IDE for M5Stack CoreP4X.
 * Installed into the p4x-sdboot `ota_0` slot; reset returns to the boot menu. */

#define AH_NAME "P4X AppHub"
#define AH_VERSION "1.0.0"

#define AH_SD_MOUNT "/sdcard"
#define AH_APPS_DIR "/sdcard/apps"
#define AH_UPLOAD_DIR "/sdcard/upload"
#define AH_DEV_RUN_ID "devrun"

#define AH_MAX_APPS 32
#define AH_MAX_ID 32
