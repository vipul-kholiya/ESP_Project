/* Copy this file to wifi_secrets.h and put your real values there. */
#pragma once

/* ====== PUT YOUR WIFI NAME AND PASSWORD HERE ====== */
#define WIFI_SSID      "your-wifi-name"
#define WIFI_PASSWORD  "your-wifi-password"

/* ====== OUR OWN ACCESS POINT (for the phone) ====== */
#define AP_SSID        "ESP32_Router"
#define AP_PASSWORD    "choose-a-password"      /* at least 8 characters */

/* ====== THINGSBOARD ======
 * Device page -> "Copy access token", then paste it between the quotes.
 * Leave it empty to run without ThingsBoard. */
#define TB_ACCESS_TOKEN  ""
