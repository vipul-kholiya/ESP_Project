/*
 * lamp - the onboard RGB LED: on/off, brightness and colour.
 * The settings are saved in flash (NVS), so they survive a restart.
 *
 * It is a "smart" LED (WS2812): the colour is sent to it as data over one
 * pin, so gpio_set_level() is not enough. The led_strip library does that.
 */

#include <ctype.h>
#include <stdlib.h>
#include "lamp.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "led_strip.h"
#include "nvs.h"

/* GPIO48 on most ESP32-S3 boards. Some use GPIO38 - change it if the LED
 * does not light up. */
#define LAMP_GPIO        48

/* Brightness before anything is saved, in percent. Low, because this LED is very bright. */
#define LAMP_DEFAULT_BRIGHTNESS  10

/* Colour before anything is saved, as 0xRRGGBB (red, green, blue). White. */
#define LAMP_DEFAULT_COLOR  0xFFFFFF

/* What the LED shows during a warning, whatever the user has chosen. */
#define WARNING_COLOR       0xFF0000
#define WARNING_BRIGHTNESS  30

/* Name of our own section inside NVS. */
#define NVS_NAMESPACE  "lamp"

static const char *TAG = "lamp";

static led_strip_handle_t s_led = NULL;

/* Two tasks use the lamp (ThingsBoard commands and the edge rule). The lock
 * makes sure only one of them talks to the LED at a time. */
static SemaphoreHandle_t s_lock = NULL;

static bool s_warning = false;
static volatile bool s_on = false;
static volatile int s_brightness = LAMP_DEFAULT_BRIGHTNESS;     /* 0-100 % */
static volatile uint32_t s_color = LAMP_DEFAULT_COLOR;         /* 0xRRGGBB */

static bool lamp_update(bool on, int brightness, uint32_t color);

/* Saves the current settings. NVS skips values that have not changed, so
 * this does not wear out the flash. */
static void save_settings(void)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_u8(nvs, "on", s_on);
        if (err == ESP_OK) {
            err = nvs_set_u8(nvs, "brightness", s_brightness);
        }
        if (err == ESP_OK) {
            err = nvs_set_u32(nvs, "color", s_color);
        }
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Could not save the settings: %s", esp_err_to_name(err));
    }
}

/* Loads the saved settings and applies them. Anything that was never saved
 * keeps its default: off, LAMP_DEFAULT_BRIGHTNESS, LAMP_DEFAULT_COLOR. */
static void restore_settings(void)
{
    uint8_t on = 0;
    uint8_t brightness = LAMP_DEFAULT_BRIGHTNESS;
    uint32_t color = LAMP_DEFAULT_COLOR;

    nvs_handle_t nvs;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) == ESP_OK) {
        /* If a value is missing, nvs_get leaves our default untouched. */
        nvs_get_u8(nvs, "on", &on);
        nvs_get_u8(nvs, "brightness", &brightness);
        nvs_get_u32(nvs, "color", &color);
        nvs_close(nvs);
    }
    if (brightness > 100) {
        brightness = LAMP_DEFAULT_BRIGHTNESS;
    }
    lamp_update(on != 0, brightness, color & 0xFFFFFF);
}

void lamp_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        ESP_LOGE(TAG, "Out of memory, the lamp is off");
        return;
    }

    led_strip_config_t strip_config = {
        .strip_gpio_num = LAMP_GPIO,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
    };
    led_strip_rmt_config_t rmt_config = {
        .resolution_hz = 10 * 1000 * 1000,
    };
    esp_err_t err = led_strip_new_rmt_device(&strip_config, &rmt_config, &s_led);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not set up the LED: %s", esp_err_to_name(err));
        s_led = NULL;
        return;
    }
    restore_settings();
}

/* Sends one colour to the LED. */
static bool show(bool on, int brightness, uint32_t color)
{
    /* Split 0xRRGGBB into its three parts (0-255 each), then dim each one. */
    uint32_t percent = on ? brightness : 0;
    uint32_t red   = ((color >> 16) & 0xFF) * percent / 100;
    uint32_t green = ((color >> 8)  & 0xFF) * percent / 100;
    uint32_t blue  = (color         & 0xFF) * percent / 100;

    esp_err_t err = led_strip_set_pixel(s_led, 0, red, green, blue);
    if (err == ESP_OK) {
        err = led_strip_refresh(s_led);     /* send the colour to the LED */
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not set the LED: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

/* Shows the wanted state and saves it. Call only while holding the lock. */
static bool lamp_update(bool on, int brightness, uint32_t color)
{
    /* During a warning the LED stays red, but we still remember the change. */
    if (!s_warning && !show(on, brightness, color)) {
        return false;
    }

    s_on = on;
    s_brightness = brightness;
    s_color = color;
    ESP_LOGI(TAG, "Lamp %s, brightness %d%%, colour #%06lX",
             on ? "ON" : "OFF", brightness, (unsigned long)color);
    save_settings();
    return true;
}

bool lamp_set(bool on)
{
    if (s_led == NULL) {
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool ok = lamp_update(on, s_brightness, s_color);
    xSemaphoreGive(s_lock);
    return ok;
}

bool lamp_set_brightness(int percent)
{
    if (percent < 0 || percent > 100) {
        ESP_LOGW(TAG, "Brightness must be 0-100, got %d", percent);
        return false;
    }
    if (s_led == NULL) {
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool ok = lamp_update(s_on, percent, s_color);
    xSemaphoreGive(s_lock);
    return ok;
}

bool lamp_set_color(const char *hex)
{
    if (hex[0] == '#') {
        hex++;
    }
    /* Must be exactly 6 hex digits: RRGGBB */
    int digits = 0;
    while (isxdigit((unsigned char)hex[digits])) {
        digits++;
    }
    if (digits != 6 || hex[6] != '\0') {
        ESP_LOGW(TAG, "Colour must look like #FF0000");
        return false;
    }
    if (s_led == NULL) {
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool ok = lamp_update(s_on, s_brightness, strtoul(hex, NULL, 16));
    xSemaphoreGive(s_lock);
    return ok;
}

void lamp_set_warning(bool on)
{
    if (s_led == NULL) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_warning = on;
    if (on) {
        show(true, WARNING_BRIGHTNESS, WARNING_COLOR);
    } else {
        show(s_on, s_brightness, s_color);      /* back to the user's settings */
    }
    xSemaphoreGive(s_lock);
}

uint32_t lamp_get_color(void)
{
    return s_color;
}

int lamp_get_brightness(void)
{
    return s_brightness;
}

bool lamp_is_on(void)
{
    return s_on;
}
