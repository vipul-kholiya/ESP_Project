#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Sets up the onboard RGB LED and restores its last saved state. Call once at
 * power-on, after nvs_flash_init(). */
void lamp_init(void);

/* Switches the lamp on or off. Returns false if the LED could not be set. */
bool lamp_set(bool on);

/* Sets the brightness, 0-100 percent. If the lamp is off it stays off, and the
 * new brightness is used the next time it is switched on. Returns false if the
 * value is out of range or the LED could not be set. */
bool lamp_set_brightness(int percent);

/* Current brightness in percent. */
int lamp_get_brightness(void);

/* Sets the colour from text such as "#FF0000" (red). Like the brightness, it is
 * remembered while the lamp is off. Returns false if the text is not valid. */
bool lamp_set_color(const char *hex);

/* Current colour as 0xRRGGBB. */
uint32_t lamp_get_color(void);

/* While the warning is on, the LED is red whatever the user has chosen. The
 * user's settings can still change and are shown again when it ends. */
void lamp_set_warning(bool on);

/* True if the lamp is on. */
bool lamp_is_on(void);
