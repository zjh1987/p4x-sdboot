#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef struct {
    bool link_up;
    int speed_mbps;
    char ip[16];
    char netmask[16];
    char gw[16];
    char mac[18];
} ah_net_info_t;

/* Starts wired Ethernet (CoreP4X base: IP101 PHY on RMII, PHY addr 1,
 * reset GPIO52).  Requires esp_netif_init() and the default event loop. */
esp_err_t ah_net_start(void);
void ah_net_get_info(ah_net_info_t *out);
bool ah_net_has_ip(void);
