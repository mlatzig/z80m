#include <stdint.h>

#include "dir.h"

/*
 * A pattern against a name, both 11 bytes as in an FCB. No CP/M calls, so
 * the host tests it. '?' matches any character, as in the BDOS's search;
 * the name's attribute bits are already masked by dir_scan.
 */

uint8_t dir_match(const char *pattern, const char *name) {
    uint8_t i;

    for (i = 0; i < DIR_NAME_LEN; i++) {
        if ((pattern[i] != '?') && (pattern[i] != name[i])) {
            return 0;
        }
    }
    return 1;
}
