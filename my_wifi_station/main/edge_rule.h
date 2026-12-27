#pragma once

#include <stdbool.h>

/* Starts the local temperature rule in its own task:
 *   chip temperature >= limit            -> warning on,  LED turns red
 *   chip temperature <= limit - 2 deg C  -> warning off, LED back to normal
 * It needs no WiFi and no cloud. Call once at power-on, after lamp_init(). */
void edge_rule_start(void);

/* Changes the limit (20-80 deg C) and saves it in flash. Returns false if the
 * value is out of range. */
bool edge_rule_set_limit(int celsius);

/* Current limit in deg C. */
int edge_rule_get_limit(void);

/* True while the temperature is too high. */
bool edge_rule_is_overheating(void);

/* Writes the latest chip temperature. Returns false if there is no reading. */
bool edge_rule_get_temperature(float *celsius);
