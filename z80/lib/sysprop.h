/*
 * The machine's properties, as a CP/M program sees them.
 *
 * THE STORE IS THE CONTROLLER'S, and there is no port to read a slot. What
 * there is, is the CCP's own expansion: a line with %NAME goes out
 * to the scratchpad, IOREQ $1A replaces the name by its value, and the line
 * comes back. Asking for "%ROWS" alone is therefore asking for the value of
 * ROWS -- without a firmware change and without a second way into the store.
 *
 * An unknown name stays as typed. So a line that comes back still holding
 * "%NAME" means "not set", and so does a refusal or a port nobody serves
 * (another machine reads $FF from it).
 */
#ifndef SYSPROP_H
#define SYSPROP_H

#include <stdint.h>

/* Characters of a value (property store), without the NUL. */
#define SYSPROP_VALUE_MAX   24

/* A "none" no value can be: numbers are 0-255. */
#define SYSPROP_NONE        0xFFFF

/*
 * Reads a property.
 *
 * @param name (I) Well-formed key: 1-8 characters A-Z 0-9 _.
 * @param value (O) SYSPROP_VALUE_MAX + 1 bytes; the value and a NUL when set.
 * @return 1 when the property is set, 0 when not (value untouched).
 */
uint8_t sysprop_get(const char *name, char *value);

/*
 * Reads a property as a number.
 *
 * @param name (I) Well-formed key.
 * @param none (I) Returned when the property is not set or not a number.
 * @return The number (0-255) or none.
 */
uint16_t sysprop_num(const char *name, uint16_t none);

/*
 * The number rule, without the port: 1-3 decimal digits and nothing else,
 * at most 255. No CP/M calls (host-tested).
 *
 * @param value (I) NUL terminated.
 * @param none (I) Returned for anything else.
 * @return The number or none.
 */
uint16_t sysprop_parse(const char *value, uint16_t none);

#endif
