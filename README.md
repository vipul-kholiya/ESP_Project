# ESP32-S3 Learning Projects

Small projects I am building while learning ESP32-S3 development with
[ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/).

| Project | What it does | Status |
|---|---|---|
| [my_wifi_station](my_wifi_station) | Turns the board into a small Wi-Fi router and sends its readings to ThingsBoard, which can also control the onboard LED | Working project |
| [iiot_edge_gateway](iiot_edge_gateway) | Drives UART and GPIO through hardware registers | Early demo, no gateway features yet |
| [my_new_project_GPIO](my_new_project_GPIO) | Empty starter project | Not started |

My step-by-step plan for learning edge computing is in [LEARNING.md](LEARNING.md).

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

If the home Wi-Fi drops later, the board reconnects by itself. It checks every
10 seconds.

It also logs download and upload speed every 2 seconds while a client is using
data. Log output is on the board's native USB port (USB Serial/JTAG).

### Set your Wi-Fi details first

The project does not compile without `wifi_secrets.h`. In
`my_wifi_station/main`, copy `wifi_secrets.example.h` to `wifi_secrets.h` and
fill in your values. The access point password needs at least 8 characters.
Git ignores `wifi_secrets.h`, so your passwords stay on your PC.

### Pin diagram

No wiring is needed. Wi-Fi uses the radio and antenna on the ESP32-S3 module, so
a USB cable is enough.

```
                 +-----------------------+
  Home Wi-Fi ~~~ | Antenna (built in)    | ~~~ Phone
                 |                       |
                 |       ESP32-S3        |
                 |                       |
  RESET button --| EN            GPIO19  |-- USB D-  (native USB port:
  BOOT button  --| GPIO0         GPIO20  |-- USB D+   flashing and logs)
                 |               GPIO48  |-- onboard RGB LED
                 |                       |
                 | 5V / GND              |-- power from USB
                 +-----------------------+
```

The BOOT button is only used to enter flashing mode. The code does not read it.

### Flash map

The project is set up for a board with **16 MB of flash** (ESP32-S3-N16R8). The
map is in `my_wifi_station/partitions.csv`:

| Area | Size | What it holds |
|---|---|---|
| `nvs` | 16 KB | Saved settings |
| `otadata` | 8 KB | Remembers which app to start |
| `phy_init` | 4 KB | Radio data |
| `ota_0` | 4 MB | The app |
| `ota_1` | 4 MB | Second app area, reserved for updates over Wi-Fi (not written yet) |

For a board with less flash, change the flash size in `idf.py menuconfig` and
make the two app areas smaller.

### Startup flow

```mermaid
flowchart TD
    A[Power on] --> B["init_nvs()<br/>prepare flash storage"]
    B --> L["lamp_init()<br/>set up the LED, restore its last state"]
    L --> R["edge_rule_start()<br/>check the temperature every second"]
    R --> C["wifi_ap_start()<br/>start our own access point"]
    C -->|failed| X[Log error and stop]
    C -->|started| D["wifi_connect()<br/>join home Wi-Fi, wait up to 10 s"]
    D --> T["thingsboard_start()<br/>connect in the background"]
    T --> E[Wait 10 s]
    E --> F{Home Wi-Fi connected?}
    F -->|no| G["wifi_reconnect_if_needed()<br/>start new attempts"]
    F -->|yes| H["thingsboard_send_telemetry()<br/>send readings if ThingsBoard is connected"]
    G --> H
    H --> E
```

Internet sharing turns on each time the board gets an IP address from the home
router.

### How a phone gets internet

```mermaid
flowchart LR
    P["Phone<br/>192.168.4.x"] <--> AP["ESP32 access point<br/>192.168.4.1"]
    AP <--> N["NAT"]
    N <--> S["ESP32 as Wi-Fi client<br/>IP from home router"]
    S <--> R["Home router"]
    R <--> I["Internet"]
```

NAT (Network Address Translation) replaces the phone's address with the ESP32's
own address, so the home router sees only one device.

### ThingsBoard

The board sends its readings to [ThingsBoard Cloud](https://thingsboard.cloud)
every 10 seconds over encrypted MQTT (port 8883).

1. Create a device in ThingsBoard and click **Copy access token**.
2. Paste the token into `TB_ACCESS_TOKEN` in `wifi_secrets.h`, then build and
   flash. Leave it empty to run without ThingsBoard.
3. Open the device's **Latest telemetry** tab to see the readings.

| Key | Meaning |
|---|---|
| `chip_temp` | Temperature inside the chip in °C (not the room) |
| `wifi_rssi` | Home Wi-Fi signal strength in dBm |
| `ap_clients` | Devices connected to the access point |
| `download_kbps`, `upload_kbps` | Router speed in kbit/s |
| `uptime_s` | Seconds since power-on |
| `free_heap` | Free memory in bytes |
| `lamp_state` | `true` when the LED is on |
| `lamp_brightness` | LED brightness in percent |
| `lamp_color` | LED colour as `#RRGGBB` |
| `temp_limit` | Limit of the local temperature rule in °C |
| `overheat` | `true` while the chip is above the limit |

#### Control the onboard LED

Dashboard widgets control the RGB LED by sending RPC commands to the device:

| Method | Params | Example widget |
|---|---|---|
| `setState` | `true` or `false` | Switch |
| `setBrightness` | Number from 0 to 100 | Knob or slider |
| `setColor` | Text such as `#FF0000` | One button per colour |
| `setTempLimit` | Number from 20 to 80 | Knob (see the local rule below) |

Brightness and colour changes only show while the LED is on. The board saves all
three settings in flash and restores them after a restart. The first time, the
LED is off, white and at 10% brightness.

The LED is on GPIO48. If yours does not light up, check your board's LED pin and
change `LAMP_GPIO` in `lamp.c`.

The first build downloads the MQTT, JSON and LED components, so it needs
internet.

### Local temperature rule

The board checks its chip temperature every second and decides by itself, without
the cloud:

- at or above the limit: the LED turns red
- 2 °C or more below the limit: the LED returns to the chosen colour

The limit is 65 °C until you change it with `setTempLimit`, and it is saved in
flash. The rule runs in its own task, which starts before the Wi-Fi. The code is
in `edge_rule.c`.

This is a learning example. Do not use it to protect a real machine.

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
