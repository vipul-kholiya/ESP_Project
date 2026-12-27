#include <stdio.h>
#include <string.h>
#include "console_commands.h"

#include "esp_console.h"
#include "esp_system.h"
#include "wifi_connect.h"

static const char *s_default_ssid;
static const char *s_default_password;
static const char *s_ap_ssid;
static const char *s_ap_password;

static int cmd_connect(int argc, char **argv)
{
    const char *ssid;
    const char *password;

    if (argc == 1) {
        ssid = s_default_ssid;
        password = s_default_password;
    } else if (argc == 3) {
        ssid = argv[1];
        password = argv[2];
    } else {
        printf("Usage: connect                    (use default network)\n");
        printf("       connect <ssid> <password>\n");
        return 1;
    }
    printf("Connecting to '%s'...\n", ssid);
    bool ok = wifi_connect(ssid, password, 10000);
    printf(ok ? "Connected\n" : "Failed to connect\n");
    return ok ? 0 : 1;
}

static int cmd_router(int argc, char **argv)
{
    /* Start our AP first, then join the home WiFi - internet sharing turns
     * on as soon as the home WiFi gives us an IP. */
    if (!wifi_ap_start(s_ap_ssid, s_ap_password)) {
        printf("Failed to start AP\n");
        return 1;
    }
    printf("AP '%s' is up (password: %s)\n", s_ap_ssid, s_ap_password);

    printf("Connecting to '%s'...\n", s_default_ssid);
    if (!wifi_connect(s_default_ssid, s_default_password, 10000)) {
        printf("Could not reach '%s' - AP is up but has no internet\n", s_default_ssid);
        return 1;
    }
    printf("Router ready: connect your phone to '%s'\n", s_ap_ssid);
    return 0;
}

static int cmd_speed(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "on") == 0) {
        wifi_speed_print_enable(true);
        printf("Speed log ON (prints every 2 s while a client is using data)\n");
    } else if (argc == 2 && strcmp(argv[1], "off") == 0) {
        wifi_speed_print_enable(false);
        printf("Speed log OFF\n");
    } else {
        printf("Usage: speed on|off\n");
        return 1;
    }
    return 0;
}

static int cmd_status(int argc, char **argv)
{
    char ip[16];
    if (wifi_connect_get_ip(ip, sizeof(ip))) {
        printf("Home WiFi: connected, IP: %s\n", ip);
    } else {
        printf("Home WiFi: not connected\n");
    }
    printf("AP clients: %d\n", wifi_ap_client_count());
    return 0;
}

static int cmd_restart(int argc, char **argv)
{
    printf("Restarting...\n");
    esp_restart();
    return 0;
}

void register_console_commands(const char *default_ssid, const char *default_password,
                               const char *ap_ssid, const char *ap_password)
{
    s_default_ssid = default_ssid;
    s_default_password = default_password;
    s_ap_ssid = ap_ssid;
    s_ap_password = ap_password;

    esp_console_register_help_command();

    const esp_console_cmd_t connect_cmd = {
        .command = "connect",
        .help = "Connect to WiFi: 'connect' (default network) or 'connect <ssid> <password>'",
        .hint = NULL,
        .func = &cmd_connect,
    };
    ESP_ERROR_CHECK(esp_console_cmd_register(&connect_cmd));

    const esp_console_cmd_t router_cmd = {
        .command = "router",
        .help = "Start our own AP and share the home WiFi internet with it",
        .hint = NULL,
        .func = &cmd_router,
    };
    ESP_ERROR_CHECK(esp_console_cmd_register(&router_cmd));

    const esp_console_cmd_t speed_cmd = {
        .command = "speed",
        .help = "Turn the router speed log on or off: speed on|off",
        .hint = NULL,
        .func = &cmd_speed,
    };
    ESP_ERROR_CHECK(esp_console_cmd_register(&speed_cmd));

    const esp_console_cmd_t status_cmd = {
        .command = "status",
        .help = "Show current WiFi connection status",
        .hint = NULL,
        .func = &cmd_status,
    };
    ESP_ERROR_CHECK(esp_console_cmd_register(&status_cmd));

    const esp_console_cmd_t restart_cmd = {
        .command = "restart",
        .help = "Restart the device",
        .hint = NULL,
        .func = &cmd_restart,
    };
    ESP_ERROR_CHECK(esp_console_cmd_register(&restart_cmd));
}

void start_manual_console(const char *default_ssid, const char *default_password,
                          const char *ap_ssid, const char *ap_password)
{
    /* Interactive console on whichever port is the primary console in
     * menuconfig (USB Serial/JTAG = the native USB port). */
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t repl_config = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    repl_config.prompt = "esp32>";
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    esp_console_dev_usb_serial_jtag_config_t jtag_config = ESP_CONSOLE_DEV_USB_SERIAL_JTAG_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_console_new_repl_usb_serial_jtag(&jtag_config, &repl_config, &repl));
#else
    esp_console_dev_uart_config_t uart_config = ESP_CONSOLE_DEV_UART_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_console_new_repl_uart(&uart_config, &repl_config, &repl));
#endif
    register_console_commands(default_ssid, default_password, ap_ssid, ap_password);
    ESP_ERROR_CHECK(esp_console_start_repl(repl));
}
