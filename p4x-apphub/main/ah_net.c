#include "ah_net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_check.h"
#include "esp_eth.h"
#include "esp_eth_mac_esp.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_netif_defaults.h"
#include "esp_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "AH-NET";

/* IP101 on the CoreP4X base: PHY address 1, reset on GPIO52.  The RMII pin
 * map below is the verified CoreP4X one (same as V-Cube). */
#define ETH_PHY_ADDR 1
#define ETH_PHY_RST_GPIO 52

static esp_netif_t *s_eth_netif;
static esp_eth_handle_t s_eth;
static esp_eth_mac_t *s_mac;
static ah_net_info_t s_info;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_sntp_started;

static void sntp_start(void)
{
    if (s_sntp_started) {
        return;
    }
    s_sntp_started = true;
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "pool.ntp.org");
    esp_sntp_init();
    ESP_LOGI(TAG, "SNTP started");
}

static void eth_event_handler(void *arg, esp_event_base_t base, int32_t id,
                              void *data)
{
    (void)arg;
    (void)base;
    (void)data;
    switch (id) {
    case ETHERNET_EVENT_CONNECTED: {
        eth_speed_t speed = ETH_SPEED_10M;
        eth_duplex_t duplex = ETH_DUPLEX_HALF;
        if (s_eth != NULL) {
            esp_eth_ioctl(s_eth, ETH_CMD_G_SPEED, &speed);
            esp_eth_ioctl(s_eth, ETH_CMD_G_DUPLEX_MODE, &duplex);
        }
        portENTER_CRITICAL(&s_lock);
        s_info.link_up = true;
        s_info.speed_mbps = (speed == ETH_SPEED_100M) ? 100 : 10;
        portEXIT_CRITICAL(&s_lock);
        ESP_LOGI(TAG, "eth link up %dM %s duplex", s_info.speed_mbps,
                 duplex == ETH_DUPLEX_FULL ? "full" : "half");
        break;
    }
    case ETHERNET_EVENT_DISCONNECTED:
        portENTER_CRITICAL(&s_lock);
        s_info.link_up = false;
        s_info.speed_mbps = 0;
        s_info.ip[0] = '\0';
        s_info.netmask[0] = '\0';
        s_info.gw[0] = '\0';
        portEXIT_CRITICAL(&s_lock);
        ESP_LOGW(TAG, "eth link down");
        break;
    default:
        break;
    }
}

static void ip_event_handler(void *arg, esp_event_base_t base, int32_t id,
                             void *data)
{
    (void)arg;
    (void)base;
    if (id == IP_EVENT_ETH_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
        char ip[16], mask[16], gw[16];
        snprintf(ip, sizeof(ip), IPSTR, IP2STR(&ev->ip_info.ip));
        snprintf(mask, sizeof(mask), IPSTR, IP2STR(&ev->ip_info.netmask));
        snprintf(gw, sizeof(gw), IPSTR, IP2STR(&ev->ip_info.gw));
        portENTER_CRITICAL(&s_lock);
        snprintf(s_info.ip, sizeof(s_info.ip), "%s", ip);
        snprintf(s_info.netmask, sizeof(s_info.netmask), "%s", mask);
        snprintf(s_info.gw, sizeof(s_info.gw), "%s", gw);
        portEXIT_CRITICAL(&s_lock);
        ESP_LOGI(TAG, "eth got ip %s (gw %s)", ip, gw);
        sntp_start();
    } else if (id == IP_EVENT_ETH_LOST_IP) {
        portENTER_CRITICAL(&s_lock);
        s_info.ip[0] = '\0';
        s_info.netmask[0] = '\0';
        s_info.gw[0] = '\0';
        portEXIT_CRITICAL(&s_lock);
        ESP_LOGW(TAG, "eth lost ip");
    }
}

static esp_err_t eth_init(void)
{
    esp_netif_config_t netif_cfg = ESP_NETIF_DEFAULT_ETH();
    s_eth_netif = esp_netif_new(&netif_cfg);
    ESP_RETURN_ON_FALSE(s_eth_netif != NULL, ESP_ERR_NO_MEM, TAG, "netif");
    (void)esp_netif_set_hostname(s_eth_netif, "p4x-apphub");

    eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
    eth_esp32_emac_config_t emac_cfg = ETH_ESP32_EMAC_DEFAULT_CONFIG();
    /* CoreP4X: MDIO on G36, 50 MHz REF_CLK from the PHY on G32, TX_EN G33,
     * TXD0 G41, TXD1 G35, CRS_DV G28, RXD0 G29, RXD1 G30. */
    emac_cfg.smi_gpio.mdio_num = 36;
    emac_cfg.clock_config.rmii.clock_mode = EMAC_CLK_EXT_IN;
    emac_cfg.clock_config.rmii.clock_gpio = 32;
    emac_cfg.emac_dataif_gpio.rmii.tx_en_num = 33;
    emac_cfg.emac_dataif_gpio.rmii.txd0_num = 41;
    emac_cfg.emac_dataif_gpio.rmii.txd1_num = 35;
    emac_cfg.emac_dataif_gpio.rmii.crs_dv_num = 28;
    emac_cfg.emac_dataif_gpio.rmii.rxd0_num = 29;
    emac_cfg.emac_dataif_gpio.rmii.rxd1_num = 30;

    esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&emac_cfg, &mac_cfg);
    ESP_RETURN_ON_FALSE(mac != NULL, ESP_FAIL, TAG, "mac");
    s_mac = mac;

    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
    phy_cfg.phy_addr = ETH_PHY_ADDR;
    phy_cfg.reset_gpio_num = ETH_PHY_RST_GPIO;
    esp_eth_phy_t *phy = esp_eth_phy_new_ip101(&phy_cfg);
    ESP_RETURN_ON_FALSE(phy != NULL, ESP_FAIL, TAG, "phy");

    esp_eth_config_t eth_cfg = ETH_DEFAULT_CONFIG(mac, phy);
    ESP_RETURN_ON_ERROR(esp_eth_driver_install(&eth_cfg, &s_eth), TAG,
                        "install");
    esp_eth_netif_glue_handle_t glue = esp_eth_new_netif_glue(s_eth);
    ESP_RETURN_ON_ERROR(esp_netif_attach(s_eth_netif, glue), TAG, "attach");
    return ESP_OK;
}

esp_err_t ah_net_start(void)
{
    setenv("TZ", "CST-8", 1);
    tzset();
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_ETH);
    snprintf(s_info.mac, sizeof(s_info.mac), "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    ESP_RETURN_ON_ERROR(esp_event_handler_register(
                            ETH_EVENT, ESP_EVENT_ANY_ID, eth_event_handler,
                            NULL),
                        TAG, "eth handler");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(
                            IP_EVENT, IP_EVENT_ETH_GOT_IP, ip_event_handler,
                            NULL),
                        TAG, "ip handler");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(
                            IP_EVENT, IP_EVENT_ETH_LOST_IP, ip_event_handler,
                            NULL),
                        TAG, "ip lost handler");
    ESP_RETURN_ON_ERROR(eth_init(), TAG, "eth init");
    esp_err_t err = esp_eth_start(s_eth);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "eth start: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "ethernet started (RMII, IP101) mac %s", s_info.mac);
    return ESP_OK;
}

void ah_net_get_info(ah_net_info_t *out)
{
    if (out == NULL) {
        return;
    }
    portENTER_CRITICAL(&s_lock);
    *out = s_info;
    portEXIT_CRITICAL(&s_lock);
}

bool ah_net_has_ip(void)
{
    bool has;
    portENTER_CRITICAL(&s_lock);
    has = s_info.ip[0] != '\0';
    portEXIT_CRITICAL(&s_lock);
    return has;
}
