#pragma once

/* Registers the "connect", "router", "status", and "restart" commands with
 * the console REPL. Call once, before esp_console_start_repl().
 * "connect" with no arguments uses default_ssid / default_password;
 * "router" also starts our own AP named ap_ssid / ap_password. */
void register_console_commands(const char *default_ssid, const char *default_password,
                               const char *ap_ssid, const char *ap_password);

/* Starts the "esp32>" prompt and registers the commands above. */
void start_manual_console(const char *default_ssid, const char *default_password,
                          const char *ap_ssid, const char *ap_password);
