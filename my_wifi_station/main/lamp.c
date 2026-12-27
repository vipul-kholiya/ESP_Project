/*
 * lamp - the onboard RGB LED: on/off, brightness and colour.
 *
 * It is a "smart" LED (WS2812): the colour is sent to it as data over one
 * pin, so gpio_set_level() is not enough. The led_strip library does that.
 */

#include <ctype.h>
#include <stdlib.h>
#include "lamp.h"
#include "esp_log.h"
#include "led_strip.h"

/* GPIO48 on most ESP32-S3 boards. Some use GPIO38 - change it if the LED
 * does not light up. */
#define LAMP_GPIO        48

/* Brightness at power-on, in percent. Low, because this LED is very bright. */
#define LAMP_DEFAULT_BRIGHTNESS  10

/* Colour at power-on, as 0xRRGGBB (red, green, blue). White. */
#define LAMP_DEFAULT_COLOR  0xFFFFFF

static const char *TAG = "lamp";

static led_strip_handle_t s_led = NULL;
static volatile bool s_on = false;
static volatile int s_brightness = LAMP_DEFAULT_BRIGHTNESS;     /* 0-100 % */
static volatile uint32_t s_color = LAMP_DEFAULT_COLOR;         /* 0xRRGGBB */

void lamp_init(void)
{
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
    lamp_set(false);
}

/* Sends the wanted state to the LED. */
static bool lamp_update(bool on, int brightness, uint32_t color)
{
    if (s_led == NULL) {
        return false;
    }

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

    s_on = on;
    s_brightness = brightness;
    s_color = color;
    ESP_LOGI(TAG, "Lamp %s, brightness %d%%, colour #%06lX",
             on ? "ON" : "OFF", brightness, (unsigned long)color);
    return true;
}

bool lamp_set(bool on)
{
    return lamp_update(on, s_brightness, s_color);
}

bool lamp_set_brightness(int percent)
{
    if (percent < 0 || percent > 100) {
        ESP_LOGW(TAG, "Brightness must be 0-100, got %d", percent);
        return false;
    }
    return lamp_update(s_on, percent, s_color);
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
    return lamp_update(s_on, s_brightness, strtoul(hex, NULL, 16));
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
