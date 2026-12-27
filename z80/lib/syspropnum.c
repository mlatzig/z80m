#include <stdint.h>

#include "sysprop.h"

/*
 * The digit rule on its own, so the host can test it: sysprop.c talks to the
 * ports and cannot be compiled there.
 *
 * Strict on purpose. " 8" or "8O" is a typo in the setup, and a typo that
 * silently became a number would page at some height nobody asked for; as
 * "not a number" the program falls back to its default, which is visible.
 */

/* Digits a value of 0-255 can have. */
#define _SYSPROP_DIGITS     3
#define _SYSPROP_NUM_MAX    255

uint16_t sysprop_parse(const char *value, uint16_t none) {
    uint16_t v = 0;
    uint8_t n = 0;

    while (value[n] != 0) {
        if ((n >= _SYSPROP_DIGITS) || (value[n] < '0') || (value[n] > '9')) {
            return none;
        }
        v = (uint16_t)((v * 10) + (uint16_t)(value[n] - '0'));
        n++;
    }
    if ((n == 0) || (v > _SYSPROP_NUM_MAX)) {
        return none;
    }
    return v;
}
