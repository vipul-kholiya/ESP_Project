/*
 * My first WiFi project - "Router" mode (AP + STA)
 * -------------------------------------------------
 * At power-on the board automatically:
 *   1. starts its own access point (AP_SSID) for phones, and
 *   2. joins the home WiFi (WIFI_SSID) as a client (STA),
 * then shares the home internet with the AP clients (NAT).
 * All the WiFi plumbing lives in wifi_connect.c/.h.
 */

#include "nvs_flash.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "wifi_connect.h"
#include "console_commands.h"
#include "thingsboard.h"
#include "lamp.h"
#include "edge_rule.h"

/* WiFi names and passwords live in wifi_secrets.h, which git ignores.
 * New copy of the project? Copy wifi_secrets.example.h to wifi_secrets.h
 * and fill in your own values. */
#include "wifi_secrets.h"

/* Manual console (commands: connect, router, speed, status, restart).
 * Disabled for now - the board starts as a router by itself.
 * Change to 1 to get the "esp32>" prompt back. */
#define ENABLE_MANUAL_CONSOLE  0

/* How often to check the home WiFi and send readings to ThingsBoard. */
#define UPDATE_PERIOD_MS       10000

static const char *TAG = "app_main";

/* NVS (small flash storage) must be ready before WiFi starts. */
static void init_nvs(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
}

void app_main(void)
{
    init_nvs();
    lamp_init();
    edge_rule_start();      /* before the WiFi: it must work without it */

#if ENABLE_MANUAL_CONSOLE
    start_manual_console(WIFI_SSID, WIFI_PASSWORD, AP_SSID, AP_PASSWORD);
    return;
#endif

    /* Step 1: start our own WiFi, so phones can see it straight away. */
    if (!wifi_ap_start(AP_SSID, AP_PASSWORD)) {
        ESP_LOGE(TAG, "Could not start AP '%s'", AP_SSID);
        return;
    }

    /* Step 2: join the home WiFi. Internet sharing turns on by itself
     * as soon as we are connected. */
    if (wifi_connect(WIFI_SSID, WIFI_PASSWORD, 10000)) {
        ESP_LOGI(TAG, "Router ready: connect your phone to '%s'", AP_SSID);
    }

    /* Step 3: connect to ThingsBoard Cloud (runs in the background). */
    thingsboard_start(TB_ACCESS_TOKEN);

    /* Step 4: repeat forever. Rejoin the home WiFi if it was not reachable
     * or dropped, and send our readings to ThingsBoard. */
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(UPDATE_PERIOD_MS));
        wifi_reconnect_if_needed();
        thingsboard_send_telemetry();
    }
}
