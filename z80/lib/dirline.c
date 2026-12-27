#include <stdint.h>

#include "dir.h"

/*
 * One entry as a line, and its size in KB. No CP/M calls, so the host tests
 * it. LS prints it as it is; FM pads it to its panel.
 *
 *     NAME    .TYP nnnnK R/O SYS ARC
 *
 * The name stays at the left; the size and the attribute slots are
 * right-aligned to the width, so at width 42 the ARC slot ends at column 42.
 * The slots keep their places whether set or not, so the column still scans;
 * only the trailing blanks are cut.
 */

#define _DIR_ATTR_LEN   3       /* "R/O", "SYS", "ARC" */
#define _DIR_SLOT       (1 + _DIR_ATTR_LEN)  /* a blank, then the attribute */
#define _DIR_SLOTS      3
#define _DIR_RECS_PER_K 8       /* 128-byte records in 1 KB */

uint16_t dir_kb(uint16_t records) {
    return (uint16_t)((uint16_t)(records / _DIR_RECS_PER_K) + ((records % _DIR_RECS_PER_K) ? 1 : 0));
}

/*
 * Copies an attribute slot.
 *
 * @param at (O) The slot's 4 bytes: blank + name.
 * @param on (I) Non-zero when the attribute is set.
 * @param s (I) _DIR_ATTR_LEN characters.
 */
static void _dir_slot(char *at, uint8_t on, const char *s) {
    uint8_t i;

    at[0] = ' ';
    for (i = 0; i < _DIR_ATTR_LEN; i++) {
        at[1 + i] = on ? s[i] : ' ';
    }
}

uint8_t dir_line(const struct dir_entry *e, uint8_t width, char *line) {
    uint16_t kb = dir_kb(e->records);
    uint8_t i;
    uint8_t at;

    for (i = 0; i < width; i++) {
        line[i] = ' ';
    }
    for (i = 0; i < DIR_BASE_LEN; i++) {
        line[i] = e->name[i];
    }
    line[DIR_BASE_LEN] = '.';
    for (i = DIR_BASE_LEN; i < DIR_NAME_LEN; i++) {
        line[i + 1] = e->name[i];
    }

    /* The size, right-aligned up to its K, which stands just before the
     * three attribute slots. */
    at = (uint8_t)(width - (_DIR_SLOTS * _DIR_SLOT) - 1);
    line[at] = 'K';
    do {
        line[--at] = (char)('0' + (kb % 10));
        kb = (uint16_t)(kb / 10);
    } while (kb != 0);

    at = (uint8_t)(width - (_DIR_SLOTS * _DIR_SLOT));
    _dir_slot(&line[at], (uint8_t)(e->attr & DIR_ATTR_RO), "R/O");
    _dir_slot(&line[at + _DIR_SLOT], (uint8_t)(e->attr & DIR_ATTR_SYS), "SYS");
    _dir_slot(&line[at + (2 * _DIR_SLOT)], (uint8_t)(e->attr & DIR_ATTR_ARC), "ARC");

    at = width;
    while ((at > 0) && (line[at - 1] == ' ')) {
        at--;
    }
    line[at] = 0;
    return at;
}
