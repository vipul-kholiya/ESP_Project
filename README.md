# ESP32-S3 Learning Projects

Small projects I am building while learning ESP32-S3 development with
[ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/).

| Project | What it does | Status |
|---|---|---|
| [my_wifi_station](my_wifi_station) | Turns the board into a small Wi-Fi router | Working project |
| [iiot_edge_gateway](iiot_edge_gateway) | Drives UART and GPIO through hardware registers | Early demo, no gateway features yet |
| [my_new_project_GPIO](my_new_project_GPIO) | Empty starter project | Not started |

## Requirements

- An ESP32-S3 development board
- ESP-IDF v6.0.1

## Build and flash

Run these in an ESP-IDF terminal, from inside a project folder. Replace `COMx`
with your board's serial port.

```
cd my_wifi_station
idf.py build
idf.py -p COMx flash monitor
```

Press `Ctrl+]` to leave the monitor.

## my_wifi_station

At power-on the board:

1. starts its own access point,
2. joins your home Wi-Fi, retrying until it succeeds, and
3. shares the home internet connection with devices on the access point (NAT).

It also logs download and upload speed every 2 seconds while a client is using
data. Log output is on the board's native USB port (USB Serial/JTAG).

### Set your Wi-Fi details first

The project does not compile without `wifi_secrets.h`. In
`my_wifi_station/main`, copy `wifi_secrets.example.h` to `wifi_secrets.h` and
fill in your values. The access point password needs at least 8 characters.
Git ignores `wifi_secrets.h`, so your passwords stay on your PC.

### Optional console

Set `ENABLE_MANUAL_CONSOLE` to `1` in `my_wifi_station.c` to control the board
by hand instead of starting the router automatically.

| Command | Action |
|---|---|
| `connect` | Join the default network |
| `connect <ssid> <password>` | Join another network |
| `router` | Start the access point and share the internet |
| `speed on` / `speed off` | Turn the speed log on or off |
| `status` | Show the connection, IP address and client count |
| `restart` | Restart the board |

## iiot_edge_gateway

A bare-metal style demo that writes directly to the ESP32-S3 registers instead
of using the ESP-IDF drivers. It:

- toggles GPIO2 and reads the output register back, so no LED is needed
- prints a message when the BOOT button (GPIO0) is pressed or released
- sends all of its text through UART0, so use the board's UART port to see it
