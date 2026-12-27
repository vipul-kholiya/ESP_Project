#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One-time setup: starts the network stack, the event loop, and the
 * WiFi driver. Safe to call more than once - later calls are ignored. */
bool wifi_connect_init(void);

/* Connects to the given network and blocks until one of:
 *   - connected (got an IP address)                  -> returns true
 *   - failed after retrying (bad password/out of range) -> returns false
 *   - timeout_ms elapsed with no result               -> returns false
 * Pass timeout_ms = 0 to wait forever. */
bool wifi_connect(const char *ssid, const char *password, uint32_t timeout_ms);

/* If the home WiFi is down, starts a new round of connection attempts using
 * the SSID/password from the last wifi_connect(). Does nothing if connected.
 * Returns straight away; call it regularly. */
void wifi_reconnect_if_needed(void);

/* Writes the current IP address as a string into buf (if connected).
 * Returns false and leaves buf untouched if not currently connected. */
bool wifi_connect_get_ip(char *buf, size_t len);

/* Starts our own access point next to the station link (AP+STA mode).
 * Phones that join it get internet through the home WiFi once
 * wifi_connect() has succeeded (NAT). Password: 8+ characters. */
bool wifi_ap_start(const char *ssid, const char *password);

/* Number of devices currently connected to our AP (0 if AP is off). */
int wifi_ap_client_count(void);

/* Router speed log: while a client is connected and data is flowing,
 * download/upload speed is printed every 2 s. On by default. */
void wifi_speed_print_enable(bool on);

/* Latest measured router speed in kbit/s (average over the last 2 s). */
void wifi_get_router_speed(uint32_t *down_kbps, uint32_t *up_kbps);
