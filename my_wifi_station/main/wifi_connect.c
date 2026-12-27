/*
 * wifi_connect - a thin wrapper around the ESP-IDF WiFi APIs.
 *
 * This file is the boundary between "our code" and "the library":
 *   - Everything in here (event group, retry counter, event handler)
 *     is plain C we wrote and fully control.
 *   - Every function we CALL (esp_wifi_..., esp_netif_..., esp_event_...)
 *     is ESP-IDF's public API sitting on top of the closed-source WiFi
 *     driver blobs (libnet80211.a / libpp.a). We don't reimplement those -
 *     nobody outside Espressif has the source for the actual radio/MAC layer.
 *
 * The point of this wrapper is to hide the FreeRTOS event-group plumbing
 * from the caller, so app_main() can just do:
 *
 *     if (wifi_connect("myssid", "mypass", 10000)) { ... connected ... }
 */

#include <string.h>
#include <stdio.h>
#include "wifi_connect.h"

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_mac.h"
#include "dhcpserver/dhcpserver.h"
#include "esp_netif_net_stack.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"

static const char *TAG = "wifi_connect";

#define CONNECTED_BIT   BIT0
#define FAILED_BIT      BIT1
#define MAX_RETRY       5

static EventGroupHandle_t s_event_group = NULL;
static int  s_retry_count   = 0;
static bool s_driver_ready  = false;
static bool s_connected     = false;
static char s_ip_str[16]    = {0};

static esp_netif_t *s_sta_netif = NULL;   /* our link to the home router (VK) */
static esp_netif_t *s_ap_netif  = NULL;   /* our own network for the phone   */
static bool s_ap_running = false;

/* ---------- Speed meter for the AP side ----------
 * We slip two tiny counting functions in front of lwIP's own send/receive
 * functions for the AP interface. Every packet to/from the phone passes
 * through them, so the byte counters show exactly what the router moves. */
#define SPEED_PERIOD_MS  2000

static volatile uint32_t s_ap_tx_bytes = 0;   /* ESP -> phone = phone's download */
static volatile uint32_t s_ap_rx_bytes = 0;   /* phone -> ESP = phone's upload   */
static netif_linkoutput_fn s_orig_linkoutput = NULL;
static netif_input_fn      s_orig_input      = NULL;
static bool s_speed_print = true;
static volatile uint32_t s_down_kbps = 0;     /* latest result, for wifi_get_router_speed() */
static volatile uint32_t s_up_kbps = 0;

static err_t counting_linkoutput(struct netif *netif, struct pbuf *p)
{
    s_ap_tx_bytes += p->tot_len;
    return s_orig_linkoutput(netif, p);
}

static err_t counting_input(struct pbuf *p, struct netif *netif)
{
    s_ap_rx_bytes += p->tot_len;
    return s_orig_input(p, netif);
}

/* Must run after the AP netif is started: ESP-IDF (re)creates the lwIP
 * netif on every AP start, which resets these function pointers. */
static void install_speed_counters(void)
{
    struct netif *netif = esp_netif_get_netif_impl(s_ap_netif);
    if (netif == NULL) {
        return;
    }
    if (netif->linkoutput != counting_linkoutput) {
        s_orig_linkoutput = netif->linkoutput;
        netif->linkoutput = counting_linkoutput;
    }
    if (netif->input != counting_input) {
        s_orig_input = netif->input;
        netif->input = counting_input;
    }
}

static void speed_task(void *arg)
{
    uint32_t last_tx = s_ap_tx_bytes;
    uint32_t last_rx = s_ap_rx_bytes;

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(SPEED_PERIOD_MS));

        uint32_t tx = s_ap_tx_bytes;
        uint32_t rx = s_ap_rx_bytes;
        /* bytes * 8 / ms = kbit/s (unsigned subtraction handles wrap-around) */
        uint32_t down_kbps = (tx - last_tx) * 8 / SPEED_PERIOD_MS;
        uint32_t up_kbps   = (rx - last_rx) * 8 / SPEED_PERIOD_MS;
        last_tx = tx;
        last_rx = rx;
        s_down_kbps = down_kbps;
        s_up_kbps = up_kbps;

        int clients = wifi_ap_client_count();
        if (s_speed_print && clients > 0 && (down_kbps > 0 || up_kbps > 0)) {
            ESP_LOGI(TAG, "Router speed: download %lu.%02lu Mbit/s, upload %lu.%02lu Mbit/s (%d client%s)",
                     (unsigned long)(down_kbps / 1000), (unsigned long)(down_kbps % 1000 / 10),
                     (unsigned long)(up_kbps / 1000),   (unsigned long)(up_kbps % 1000 / 10),
                     clients, clients == 1 ? "" : "s");
        }
    }
}

void wifi_get_router_speed(uint32_t *down_kbps, uint32_t *up_kbps)
{
    *down_kbps = s_down_kbps;
    *up_kbps = s_up_kbps;
}

void wifi_speed_print_enable(bool on)
{
    s_speed_print = on;
}

/* Router part: forward traffic from AP clients (phone) out through the
 * STA link (home WiFi), and tell the phone which DNS server to use.
 * Called whenever both the AP is running and the STA has an IP. */
static void share_internet(void)
{
    /* Phones get their DNS server from our DHCP server. Hand out the same
     * DNS that the home router gave us, otherwise web pages won't load. */
    esp_netif_dns_info_t dns;
    esp_netif_get_dns_info(s_sta_netif, ESP_NETIF_DNS_MAIN, &dns);
    dhcps_offer_t offer_dns = OFFER_DNS;
    esp_netif_dhcps_stop(s_ap_netif);
    esp_netif_dhcps_option(s_ap_netif, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER,
                           &offer_dns, sizeof(offer_dns));
    esp_netif_set_dns_info(s_ap_netif, ESP_NETIF_DNS_MAIN, &dns);
    esp_netif_dhcps_start(s_ap_netif);

    /* Outgoing traffic goes through the home WiFi, with NAT on the AP side
     * (needs CONFIG_LWIP_IP_FORWARD + CONFIG_LWIP_IPV4_NAPT in menuconfig). */
    esp_netif_set_default_netif(s_sta_netif);
    if (esp_netif_napt_enable(s_ap_netif) != ESP_OK) {
        ESP_LOGE(TAG, "NAT enable failed - is LWIP_IPV4_NAPT on in menuconfig?");
        return;
    }
    ESP_LOGI(TAG, "Internet sharing ON: AP clients -> home WiFi");
}

/* Called by the system event-loop task whenever a WiFi/IP event fires.
 * This is the same mechanism as before - just moved into its own file. */
static void event_handler(void *arg, esp_event_base_t event_base,
                          int32_t event_id, void *event_data)
{
    /* No esp_wifi_connect() on WIFI_EVENT_STA_START: wifi_connect() calls it
     * itself after setting the SSID/password, so calling it here too would
     * give "sta is connecting, return error". */
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        /* The reason numbers are listed in wifi_err_reason_t (ESP-IDF). */
        wifi_event_sta_disconnected_t *event = (wifi_event_sta_disconnected_t *)event_data;
        ESP_LOGW(TAG, "Disconnected from home WiFi, reason %d", event->reason);
        if (s_retry_count < MAX_RETRY) {
            s_retry_count++;
            ESP_LOGI(TAG, "Retrying to connect (%d/%d)", s_retry_count, MAX_RETRY);
            esp_wifi_connect();
        } else {
            xEventGroupSetBits(s_event_group, FAILED_BIT);
        }

    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));
        snprintf(s_ip_str, sizeof(s_ip_str), IPSTR, IP2STR(&event->ip_info.ip));
        s_connected = true;
        s_retry_count = 0;
        if (s_ap_running) {
            share_internet();   /* also re-done after an automatic reconnect */
        }
        xEventGroupSetBits(s_event_group, CONNECTED_BIT);

    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_START) {
        install_speed_counters();

    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STACONNECTED) {
        wifi_event_ap_staconnected_t *event = (wifi_event_ap_staconnected_t *)event_data;
        ESP_LOGI(TAG, "Device joined our AP, MAC " MACSTR, MAC2STR(event->mac));

    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        wifi_event_ap_stadisconnected_t *event = (wifi_event_ap_stadisconnected_t *)event_data;
        ESP_LOGI(TAG, "Device left our AP, MAC " MACSTR, MAC2STR(event->mac));
    }
}

bool wifi_connect_init(void)
{
    if (s_driver_ready) {
        return true;
    }

    s_event_group = xEventGroupCreate();
    if (s_event_group == NULL) {
        ESP_LOGE(TAG, "Failed to create event group");
        return false;
    }

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_netif_init failed: %s", esp_err_to_name(err));
        return false;
    }

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "esp_event_loop_create_default failed: %s", esp_err_to_name(err));
        return false;
    }

    s_sta_netif = esp_netif_create_default_wifi_sta();
    s_ap_netif  = esp_netif_create_default_wifi_ap();   /* only used by wifi_ap_start() */

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_init failed: %s", esp_err_to_name(err));
        return false;
    }

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &event_handler, NULL, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());

    s_driver_ready = true;
    return true;
}

bool wifi_connect(const char *ssid, const char *password, uint32_t timeout_ms)
{
    if (!wifi_connect_init()) {
        return false;
    }

    xEventGroupClearBits(s_event_group, CONNECTED_BIT | FAILED_BIT);
    s_retry_count = 0;

    wifi_config_t wifi_config = { 0 };
    strncpy((char *)wifi_config.sta.ssid, ssid, sizeof(wifi_config.sta.ssid) - 1);
    strncpy((char *)wifi_config.sta.password, password, sizeof(wifi_config.sta.password) - 1);
    wifi_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;   /* WPA2 or better */
    /* WPA3 has two ways to turn the password into a key. Allow both, because
     * some WPA3 networks accept only the newer one. */
    wifi_config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;

    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));

    /* The STA_START event handler doesn't connect, so we always kick off
     * the connection here, right after the SSID/password are set. */
    esp_wifi_connect();

    TickType_t ticks_to_wait = (timeout_ms == 0) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);

    EventBits_t bits = xEventGroupWaitBits(s_event_group,
                                           CONNECTED_BIT | FAILED_BIT,
                                           pdFALSE, pdFALSE, ticks_to_wait);

    if (bits & CONNECTED_BIT) {
        ESP_LOGI(TAG, "Connected to '%s'", ssid);
        return true;
    }

    if (bits & FAILED_BIT) {
        ESP_LOGW(TAG, "Failed to connect to '%s' after %d retries", ssid, MAX_RETRY);
    } else {
        ESP_LOGW(TAG, "Timed out connecting to '%s' after %lu ms", ssid, (unsigned long)timeout_ms);
    }
    return false;
}

void wifi_reconnect_if_needed(void)
{
    if (s_connected) {
        return;
    }
    ESP_LOGW(TAG, "Home WiFi is down, trying to reconnect");
    s_retry_count = 0;      /* give the event handler a fresh set of retries */
    /* If an attempt is already running this just returns an error, which is
     * fine - that attempt carries on. */
    esp_wifi_connect();
}

bool wifi_connect_get_ip(char *buf, size_t len)
{
    if (!s_connected) {
        return false;
    }
    strncpy(buf, s_ip_str, len - 1);
    buf[len - 1] = '\0';
    return true;
}

bool wifi_ap_start(const char *ssid, const char *password)
{
    if (!wifi_connect_init()) {
        return false;
    }
    if (strlen(password) < 8) {
        ESP_LOGE(TAG, "AP password must be at least 8 characters");
        return false;
    }

    wifi_config_t ap_config = { 0 };
    strncpy((char *)ap_config.ap.ssid, ssid, sizeof(ap_config.ap.ssid) - 1);
    ap_config.ap.ssid_len = strlen((char *)ap_config.ap.ssid);
    strncpy((char *)ap_config.ap.password, password, sizeof(ap_config.ap.password) - 1);
    ap_config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ap_config.ap.max_connection = 4;
    /* No channel set: in AP+STA mode the AP must use the same channel as
     * the home router, and the driver moves it there automatically. */

    /* STA keeps running; this just adds the AP next to it. */
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_config));

    static bool speed_task_started = false;
    if (!speed_task_started) {
        xTaskCreate(speed_task, "speed_meter", 3072, NULL, 3, NULL);
        speed_task_started = true;
    }
    s_ap_running = true;
    ESP_LOGI(TAG, "AP '%s' started, address 192.168.4.1", ssid);

    if (s_connected) {
        share_internet();   /* home WiFi already up - share it right away */
    }
    return true;
}

int wifi_ap_client_count(void)
{
    wifi_sta_list_t list;
    if (!s_ap_running || esp_wifi_ap_get_sta_list(&list) != ESP_OK) {
        return 0;
    }
    return list.num;
}
