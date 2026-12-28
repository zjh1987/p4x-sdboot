#pragma once

#include <stdbool.h>
#include "esp_err.h"

esp_err_t bootmgr_sd_mount(void);
esp_err_t bootmgr_sd_unmount(void);
esp_err_t bootmgr_sd_refresh(void);
bool bootmgr_sd_mounted(void);
uint32_t bootmgr_sd_capacity_mb(void);
