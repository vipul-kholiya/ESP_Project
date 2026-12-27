/*
 * thingsboard - sends the board's readings to ThingsBoard Cloud, and
 * controls the lamp when a command arrives from a dashboard.
 *
 * ThingsBoard's MQTT rules:
 *   - the user name is the device access token, with no password
 *   - readings are JSON text published to "v1/devices/me/telemetry"
 *   - commands arrive on "v1/devices/me/rpc/request/<number>", and the reply
 *     goes to "v1/devices/me/rpc/response/<same number>"
 */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "thingsboard.h"

#include "cJSON.h"
#include "driver/temperature_sensor.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "lamp.h"
#include "mqtt_client.h"
#include "wifi_connect.h"

#define TB_SERVER_URI       "mqtts://mqtt.thingsboard.cloud:8883"
#define TB_TELEMETRY_TOPIC  "v1/devices/me/telemetry"
#define TB_REQUEST_TOPIC    "v1/devices/me/rpc/request/"
#define TB_RESPONSE_TOPIC   "v1/devices/me/rpc/response/"

static const char *TAG = "thingsboard";

static esp_mqtt_client_handle_t s_client = NULL;
static temperature_sensor_handle_t s_temp_sensor = NULL;
static volatile bool s_connected = false;

/* Tells ThingsBoard the real state of the lamp. */
static void send_lamp_state(void)
{
    char json[96];
    snprintf(json, sizeof(json),
             "{\"lamp_state\":%s,\"lamp_brightness\":%d,\"lamp_color\":\"#%06lX\"}",
             lamp_is_on() ? "true" : "false", lamp_get_brightness(),
             (unsigned long)lamp_get_color());
    esp_mqtt_client_publish(s_client, TB_TELEMETRY_TOPIC, json, 0, 1, 0);
}

/* Handles a command: {"method":"setState","params":true}
 *                or {"method":"setBrightness","params":50}
 *                or {"method":"setColor","params":"#FF0000"} */
static void handle_command(esp_mqtt_event_handle_t event)
{
    const int prefix_len = strlen(TB_REQUEST_TOPIC);
    if (event->topic_len <= prefix_len ||
        strncmp(event->topic, TB_REQUEST_TOPIC, prefix_len) != 0 ||
        event->data_len != event->total_data_len) {     /* too long, came in pieces */
        return;
    }

    ESP_LOGI(TAG, "Command: %.*s", event->data_len, event->data);

    bool ok = false;
    cJSON *root = cJSON_ParseWithLength(event->data, event->data_len);
    const cJSON *method = cJSON_GetObjectItem(root, "method");
    const cJSON *params = cJSON_GetObjectItem(root, "params");
    if (cJSON_IsString(method) && strcmp(method->valuestring, "setState") == 0 &&
        cJSON_IsBool(params)) {
        ok = lamp_set(cJSON_IsTrue(params));
    } else if (cJSON_IsString(method) && strcmp(method->valuestring, "setBrightness") == 0 &&
               cJSON_IsNumber(params)) {
        ok = lamp_set_brightness(params->valueint);
    } else if (cJSON_IsString(method) && strcmp(method->valuestring, "setColor") == 0 &&
               cJSON_IsString(params)) {
        ok = lamp_set_color(params->valuestring);
    } else {
        ESP_LOGW(TAG, "Unknown command, ignored");
    }
    cJSON_Delete(root);

    /* Reply with the same number that is at the end of the request topic. */
    char topic[64];
    snprintf(topic, sizeof(topic), TB_RESPONSE_TOPIC "%.*s",
             event->topic_len - prefix_len, event->topic + prefix_len);
    esp_mqtt_client_publish(s_client, topic, ok ? "{\"success\":true}" : "{\"success\":false}", 0, 1, 0);
    send_lamp_state();
}

static void mqtt_event_handler(void *arg, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;

    if (event_id == MQTT_EVENT_CONNECTED) {
        s_connected = true;
        ESP_LOGI(TAG, "Connected to ThingsBoard");
        /* Subscribe on every connect: the server forgets us when we drop. */
        esp_mqtt_client_subscribe(s_client, TB_REQUEST_TOPIC "+", 1);
        send_lamp_state();
    } else if (event_id == MQTT_EVENT_DATA) {
        handle_command(event);
    } else if (event_id == MQTT_EVENT_DISCONNECTED) {
        s_connected = false;
        ESP_LOGW(TAG, "Not connected to ThingsBoard, will retry");
    } else if (event_id == MQTT_EVENT_ERROR &&
               event->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
        ESP_LOGE(TAG, "ThingsBoard refused the connection - check TB_ACCESS_TOKEN");
    }
}

/* The sensor inside the chip: it shows chip temperature, not room temperature. */
static void start_temperature_sensor(void)
{
    temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    if (temperature_sensor_install(&config, &s_temp_sensor) != ESP_OK) {
        s_temp_sensor = NULL;
        return;
    }
    ESP_ERROR_CHECK(temperature_sensor_enable(s_temp_sensor));
}

void thingsboard_start(const char *access_token)
{
    if (access_token[0] == '\0') {
        ESP_LOGW(TAG, "TB_ACCESS_TOKEN is empty - ThingsBoard is off");
        return;
    }

    start_temperature_sensor();

    esp_mqtt_client_config_t config = {
        .broker.address.uri = TB_SERVER_URI,
        .broker.verification.crt_bundle_attach = esp_crt_bundle_attach,
        .credentials.username = access_token,
    };
    s_client = esp_mqtt_client_init(&config);
    if (s_client == NULL) {
        ESP_LOGE(TAG, "Could not create the MQTT client");
        return;
    }
    ESP_ERROR_CHECK(esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID,
                                                   mqtt_event_handler, NULL));
    ESP_ERROR_CHECK(esp_mqtt_client_start(s_client));
}

void thingsboard_send_telemetry(void)
{
    if (!s_connected) {
        return;
    }

    uint32_t down_kbps, up_kbps;
    wifi_get_router_speed(&down_kbps, &up_kbps);

    char json[320];
    int len = snprintf(json, sizeof(json),
                       "{\"uptime_s\":%lu,\"free_heap\":%lu,\"ap_clients\":%d,"
                       "\"download_kbps\":%lu,\"upload_kbps\":%lu,\"lamp_state\":%s,"
                       "\"lamp_brightness\":%d,\"lamp_color\":\"#%06lX\"",
                       (unsigned long)(esp_timer_get_time() / 1000000),
                       (unsigned long)esp_get_free_heap_size(),
                       wifi_ap_client_count(),
                       (unsigned long)down_kbps, (unsigned long)up_kbps,
                       lamp_is_on() ? "true" : "false", lamp_get_brightness(),
                       (unsigned long)lamp_get_color());

    /* Only send these two when the reading worked. */
    wifi_ap_record_t home_wifi;
    if (esp_wifi_sta_get_ap_info(&home_wifi) == ESP_OK) {
        len += snprintf(json + len, sizeof(json) - len, ",\"wifi_rssi\":%d", home_wifi.rssi);
    }
    float chip_temp;
    if (s_temp_sensor != NULL && temperature_sensor_get_celsius(s_temp_sensor, &chip_temp) == ESP_OK) {
        len += snprintf(json + len, sizeof(json) - len, ",\"chip_temp\":%.1f", chip_temp);
    }
    snprintf(json + len, sizeof(json) - len, "}");

    if (esp_mqtt_client_publish(s_client, TB_TELEMETRY_TOPIC, json, 0, 1, 0) < 0) {
        ESP_LOGW(TAG, "Could not send telemetry");
    } else {
        ESP_LOGI(TAG, "Sent: %s", json);
    }
}
