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
#include "esp_console.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "wifi_connect.h"
#include "console_commands.h"

/* WiFi names and passwords live in wifi_secrets.h, which git ignores.
 * New copy of the project? Copy wifi_secrets.example.h to wifi_secrets.h
 * and fill in your own values. */
#include "wifi_secrets.h"

/* Manual console (commands: connect, router, speed, status, restart).
 * Disabled for now - the board starts as a router by itself.
 * Change to 1 to get the "esp32>" prompt back. */
#define ENABLE_MANUAL_CONSOLE  0

/* If the home WiFi can't be reached at power-on, try again after this long. */
#define STA_RETRY_DELAY_MS     10000

static const char *TAG = "app_main";

#if ENABLE_MANUAL_CONSOLE
static void start_manual_console(void)
{
    /* Interactive console on whichever port is the primary console in
     * menuconfig (USB Serial/JTAG = the native USB port, COM11). */
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t repl_config = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    repl_config.prompt = "esp32>";
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    esp_console_dev_usb_serial_jtag_config_t jtag_config = ESP_CONSOLE_DEV_USB_SERIAL_JTAG_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_console_new_repl_usb_serial_jtag(&jtag_config, &repl_config, &repl));
#else
    esp_console_dev_uart_config_t uart_config = ESP_CONSOLE_DEV_UART_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_console_new_repl_uart(&uart_config, &repl_config, &repl));
#endif
    register_console_commands(WIFI_SSID, WIFI_PASSWORD, AP_SSID, AP_PASSWORD);
    ESP_ERROR_CHECK(esp_console_start_repl(repl));
}
#endif

void app_main(void)
{
    /* NVS must be ready before esp_wifi_init() - see wifi_connect_init() */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

#if ENABLE_MANUAL_CONSOLE
    ESP_LOGI(TAG, "Ready. Type 'connect' to join '%s', 'router' to also share it as '%s', or 'help'.",
             WIFI_SSID, AP_SSID);
    start_manual_console();
#else
    /* 1. AP first, so phones can see "ESP32_Router" straight away. */
    if (!wifi_ap_start(AP_SSID, AP_PASSWORD)) {
        ESP_LOGE(TAG, "Could not start AP '%s'", AP_SSID);
        return;
    }

    /* 2. Join the home WiFi. Internet sharing turns on automatically once
     *    we get an IP. Keep trying if the router isn't reachable yet
     *    (e.g. it is still booting after a power cut). */
    while (true) {
        ESP_LOGI(TAG, "Connecting to '%s'...", WIFI_SSID);
        if (wifi_connect(WIFI_SSID, WIFI_PASSWORD, 10000)) {
            break;
        }
        ESP_LOGW(TAG, "Could not reach '%s', retrying in %d s", WIFI_SSID, STA_RETRY_DELAY_MS / 1000);
        vTaskDelay(pdMS_TO_TICKS(STA_RETRY_DELAY_MS));
    }

    ESP_LOGI(TAG, "Router ready: connect your phone to '%s' (password: %s)", AP_SSID, AP_PASSWORD);
#endif
}
