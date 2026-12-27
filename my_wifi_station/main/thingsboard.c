/*
 * thingsboard - sends the board's readings to ThingsBoard Cloud.
 *
 * ThingsBoard's MQTT rules:
 *   - the user name is the device access token, with no password
 *   - readings are JSON text published to "v1/devices/me/telemetry"
 */

#include <stdbool.h>
#include <stdio.h>
#include "thingsboard.h"

#include "driver/temperature_sensor.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mqtt_client.h"
#include "wifi_connect.h"

#define TB_SERVER_URI       "mqtts://mqtt.thingsboard.cloud:8883"
#define TB_TELEMETRY_TOPIC  "v1/devices/me/telemetry"

static const char *TAG = "thingsboard";

static esp_mqtt_client_handle_t s_client = NULL;
static temperature_sensor_handle_t s_temp_sensor = NULL;
static volatile bool s_connected = false;

static void mqtt_event_handler(void *arg, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;

    if (event_id == MQTT_EVENT_CONNECTED) {
        s_connected = true;
        ESP_LOGI(TAG, "Connected to ThingsBoard");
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

    char json[256];
    int len = snprintf(json, sizeof(json),
                       "{\"uptime_s\":%lu,\"free_heap\":%lu,\"ap_clients\":%d,"
                       "\"download_kbps\":%lu,\"upload_kbps\":%lu",
                       (unsigned long)(esp_timer_get_time() / 1000000),
                       (unsigned long)esp_get_free_heap_size(),
                       wifi_ap_client_count(),
                       (unsigned long)down_kbps, (unsigned long)up_kbps);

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
