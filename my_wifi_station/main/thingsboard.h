#pragma once

/* Connects to ThingsBoard Cloud over encrypted MQTT, using the device's
 * access token. Call once, after the WiFi is started. It connects and
 * reconnects by itself in the background. It also listens for these commands:
 *   setState       params true/false   switch the lamp on or off
 *   setBrightness  params 0-100        lamp brightness in percent
 *   setColor       params "#RRGGBB"    lamp colour
 *   setTempLimit   params 20-80        limit of the local temperature rule */
void thingsboard_start(const char *access_token);

/* Sends one set of readings. Does nothing while not connected. */
void thingsboard_send_telemetry(void);
