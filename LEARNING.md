# Edge Computing: My Learning Plan

Edge computing means the board makes decisions itself, and the cloud is used for
history, dashboards and settings.

Do the tasks in order. Each one builds on the one before. Tick a box by changing
`[ ]` to `[x]`.

| Task | Topic | New hardware |
|---|---|---|
| 1 | Local rule | None |
| 2 | Send less data | None |
| 3 | Store and forward | None |
| 4 | Industrial gateway (Modbus) | None to start, RS485 adapter later |
| 5 | Small AI model on the board | Vibration sensor |

---

## Task 1: Local rule

**Goal:** the LED turns red when the chip is too hot, even with no internet.

**Learn:** FreeRTOS tasks, limits, hysteresis, sharing the LED between two tasks
with a mutex.

**Code:** `my_wifi_station/main/edge_rule.c`

- [ ] Read `check_rule()` and explain it in your own words
- [x] Add a knob for `setTempLimit` (20 to 80) to the dashboard
- [x] Set the limit below the current `chip_temp`: the LED turns red
- [ ] Set the limit back to 65: the LED returns to its normal colour
- [ ] Turn the hotspot off, restart the board, and check the rule still works

**Practice:**

- [ ] Change `HYSTERESIS_C` to 0, set the limit equal to `chip_temp`, and watch
      what happens. Then change it back to 2.
- [ ] Make the LED blink red instead of staying red
- [ ] Add a second level: orange when it is 5 degrees below the limit

**Done when:** the LED reacts within about a second with the hotspot turned off.

---

## Task 2: Send less data

**Goal:** send a reading only when it matters.

**Learn:** averages, minimum and maximum, sending on change.

- [ ] Read the temperature every second, but send the average, minimum and
      maximum once a minute
- [ ] Send at once if the temperature changes by more than 2 degrees
- [ ] Send at least every 5 minutes, so ThingsBoard knows the board is alive

**Practice:**

- [ ] Count the messages per hour before and after

**Done when:** the dashboard is still useful with far fewer messages.

> The offline alarm uses `inactivityTimeout`. Make it longer than the longest gap
> between messages, or the alarm will go off by mistake.

---

## Task 3: Store and forward

**Goal:** lose no readings when the internet is down.

**Learn:** ring buffers, real time from the internet (SNTP), timestamps.

- [ ] Get the real time with SNTP after the Wi-Fi connects
- [ ] While offline, keep readings with their time in a ring buffer in memory
- [ ] After reconnecting, send the stored readings with their original time:
      `{"ts": 1767225600000, "values": {"chip_temp": 45.2}}`
- [ ] When the buffer is full, drop the oldest reading

**Practice:**

- [ ] Turn the hotspot off for 5 minutes, then look for a gap in the chart
- [ ] Work out how many hours of readings fit in memory
- [ ] Harder: store them in flash, so they survive a power cut

**Done when:** the chart has no gap after 5 minutes offline.

---

## Task 4: Industrial gateway

**Goal:** read an industrial device and send its data to ThingsBoard. This is what
the `iiot_edge_gateway` project is meant to become.

**Learn:** Modbus registers, polling, handling a device that does not answer.

- [ ] Learn the basics: holding registers, function codes, slave address
- [ ] Run a free Modbus TCP simulator on the PC
- [ ] Read one register from the simulator with the ESP32
- [ ] Send the value to ThingsBoard
- [ ] Use Tasks 1 to 3 on it: local rule, fewer messages, store and forward

**Practice:**

- [ ] Stop the simulator and check that the gateway reports it and recovers
- [ ] Write a register from the dashboard
- [ ] Later: read a real device over RS485 (Modbus RTU)

**Done when:** a value changed in the simulator appears on the dashboard.

---

## Task 5: Small AI model on the board

**Goal:** the board recognises something unusual by itself, such as a strange
vibration.

**Learn:** collecting data, training a model on the PC, running it on the ESP32.

- [ ] Connect a vibration sensor, for example an MPU6050 or ADXL345
- [ ] Record normal and unusual vibration
- [ ] Train a small model, for example with Edge Impulse or ESP-DL
- [ ] Run it on the ESP32-S3 and send only the result to ThingsBoard

**Practice:**

- [ ] First solve it with a simple limit, like Task 1, then compare the two

**Done when:** the board reports "normal" or "unusual" with no internet.

---

## My notes

Write down what you learned, what went wrong, and how you fixed it.
