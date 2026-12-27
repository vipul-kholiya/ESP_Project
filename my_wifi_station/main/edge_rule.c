/*
 * edge_rule - a decision made on the board itself ("edge computing").
 *
 * Every second: read the chip temperature, compare it with the limit, and act.
 * The cloud can change the limit and see the result, but it is not needed:
 * the rule keeps working when the WiFi or the internet is down.
 */

#include <stdint.h>
#include "edge_rule.h"

#include "driver/temperature_sensor.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lamp.h"
#include "nvs.h"

#define CHECK_PERIOD_MS   1000

/* Limit before anything is saved. The chip normally runs at 45-55 deg C. */
#define DEFAULT_LIMIT_C   65
#define MIN_LIMIT_C       20
#define MAX_LIMIT_C       80

/* The warning ends only when it is this much cooler than the limit. Without
 * this gap (called hysteresis) the LED would flicker around the limit. */
#define HYSTERESIS_C      2

#define NVS_NAMESPACE     "edge_rule"

static const char *TAG = "edge_rule";

static temperature_sensor_handle_t s_sensor = NULL;
static volatile int   s_limit = DEFAULT_LIMIT_C;
static volatile bool  s_overheating = false;
static volatile float s_temperature = 0;
static volatile bool  s_have_reading = false;

static void load_limit(void)
{
    uint8_t limit = DEFAULT_LIMIT_C;
    nvs_handle_t nvs;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) == ESP_OK) {
        nvs_get_u8(nvs, "limit", &limit);   /* keeps the default if not saved */
        nvs_close(nvs);
    }
    if (limit >= MIN_LIMIT_C && limit <= MAX_LIMIT_C) {
        s_limit = limit;
    }
}

/* THE RULE: one new temperature in, a decision out. */
static void check_rule(float temperature)
{
    int limit = s_limit;

    if (!s_overheating && temperature >= limit) {
        s_overheating = true;
        ESP_LOGW(TAG, "Too hot: %.1f C (limit %d C) - LED red", temperature, limit);
        lamp_set_warning(true);
    } else if (s_overheating && temperature <= limit - HYSTERESIS_C) {
        s_overheating = false;
        ESP_LOGI(TAG, "Back to normal: %.1f C (limit %d C)", temperature, limit);
        lamp_set_warning(false);
    }
}

static void edge_rule_task(void *arg)
{
    while (1) {
        float temperature;
        if (temperature_sensor_get_celsius(s_sensor, &temperature) == ESP_OK) {
            s_temperature = temperature;
            s_have_reading = true;
            check_rule(temperature);
        } else {
            s_have_reading = false;
        }
        vTaskDelay(pdMS_TO_TICKS(CHECK_PERIOD_MS));
    }
}

void edge_rule_start(void)
{
    load_limit();

    /* The sensor inside the chip: chip temperature, not room temperature. */
    temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    esp_err_t err = temperature_sensor_install(&config, &s_sensor);
    if (err == ESP_OK) {
        err = temperature_sensor_enable(s_sensor);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "No temperature sensor, rule is off: %s", esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "Rule started, limit %d C", s_limit);
    if (xTaskCreate(edge_rule_task, "edge_rule", 4096, NULL, 4, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Could not start the rule task");
    }
}

bool edge_rule_set_limit(int celsius)
{
    if (celsius < MIN_LIMIT_C || celsius > MAX_LIMIT_C) {
        ESP_LOGW(TAG, "Limit must be %d-%d C, got %d", MIN_LIMIT_C, MAX_LIMIT_C, celsius);
        return false;
    }
    s_limit = celsius;      /* the task uses it at its next check */
    ESP_LOGI(TAG, "New limit: %d C", celsius);

    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_u8(nvs, "limit", celsius);
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Could not save the limit: %s", esp_err_to_name(err));
    }
    return true;
}

int edge_rule_get_limit(void)
{
    return s_limit;
}

bool edge_rule_is_overheating(void)
{
    return s_overheating;
}

bool edge_rule_get_temperature(float *celsius)
{
    if (!s_have_reading) {
        return false;
    }
    *celsius = s_temperature;
    return true;
}
