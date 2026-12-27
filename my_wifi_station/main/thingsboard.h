#pragma once

/* Connects to ThingsBoard Cloud over encrypted MQTT, using the device's
 * access token. Call once, after the WiFi is started. It connects and
 * reconnects by itself in the background. */
void thingsboard_start(const char *access_token);

/* Sends one set of readings. Does nothing while not connected. */
void thingsboard_send_telemetry(void);
