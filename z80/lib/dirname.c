#include <stdint.h>

#include "dir.h"

/*
 * Drive/user prefixes and 8.3 names as the user types them, and the two
 * small formatters every tool needs (a number, a DU:). No CP/M calls, so
 * the host tests it. Shared by LS (its command tail) and FM (^K U, ^K R,
 * ^K F and the properties FM_LEFT/FM_RIGHT).
 *
 * The user rule is the prompt's: one or two digits, 0-15, so "B16:" is an
 * error here as it is at the prompt. Drives A-D only; E-P would end in a BDOS
 * select error and a warm boot (the CCP's PATH search skips them for that).
 *
 * The name follows the CCP: name up to 8 and type up to 3 characters, blank
 * padded, '*' fills the rest of its part with '?'. Anything after a '*' in
 * the same part, a part too long or a character the CCP treats as a
 * delimiter ends the name; the caller decides whether what follows is fine.
 */

#define _DIR_TYPE_PART  3
#define _DIR_USER_DIGITS 2
#define _DIR_CASE_BIT   0x20
#define _DIR_FIRST      '!'     /* printable, not blank */
#define _DIR_DIGITS_MAX 5       /* 65535 */
#define _DIR_LAST       '~'

/*
 * Tells whether a character may stand in a file name.
 *
 * @param c (I) Character.
 * @return 1 if so.
 */
static uint8_t _dir_name_char(char c) {
    const char *bad = "<>.,;:=[]|*";

    if ((c < _DIR_FIRST) || (c > _DIR_LAST)) {
        return 0;
    }
    while (*bad != 0) {
        if (*bad++ == c) {
            return 0;
        }
    }
    return 1;
}

char dir_upper(char c) {
    return ((c >= 'a') && (c <= 'z')) ? (char)(c & ~_DIR_CASE_BIT) : c;
}

/*
 * Fills one part of a name.
 *
 * @param s (I/O) The text; advanced past the part.
 * @param out (O) len bytes.
 * @param len (I) DIR_BASE_LEN or _DIR_TYPE_PART.
 * @return 1 when the part is good.
 */
static uint8_t _dir_part(const char **s, char *out, uint8_t len) {
    uint8_t n = 0;
    char c;

    while (n < len) {
        out[n++] = ' ';
    }
    n = 0;
    for (;;) {
        c = dir_upper(**s);
        if (c == '*') {
            while (n < len) {
                out[n++] = '?';
            }
            (*s)++;
            c = **s;
            return (uint8_t)((c == 0) || (c == ' ') || (c == '.'));
        }
        if (!_dir_name_char(c)) {
            return 1;               /* the end of the part, the caller decides */
        }
        if (n >= len) {
            return 0;
        }
        out[n++] = c;
        (*s)++;
    }
}

uint8_t dir_du(const char *s, uint8_t *drive, uint8_t *user) {
    const char *p = s;
    uint8_t u = 0;
    uint8_t digits = 0;
    char c = dir_upper(*p++);

    if ((c < 'A') || (c >= (char)('A' + DIR_DRIVES))) {
        return 0;
    }
    while ((*p >= '0') && (*p <= '9')) {
        if (++digits > _DIR_USER_DIGITS) {
            return 0;
        }
        u = (uint8_t)((u * 10) + (uint8_t)(*p++ - '0'));
    }
    if ((digits != 0) && (u > DIR_USER_MAX)) {
        return 0;
    }
    if (*p == ':') {
        p++;
    } else if (*p != 0) {
        return 0;
    }
    *drive = (uint8_t)(c - 'A');
    *user = (digits != 0) ? u : DIR_SAME;
    return (uint8_t)(p - s);
}

uint8_t dir_pattern(const char **s, char *name) {
    if (!_dir_part(s, name, DIR_BASE_LEN)) {
        return 0;
    }
    if (**s == '.') {
        (*s)++;
    }
    return _dir_part(s, &name[DIR_BASE_LEN], _DIR_TYPE_PART);
}

uint8_t dir_num(char *buf, uint16_t v) {
    char tmp[_DIR_DIGITS_MAX];
    uint8_t n = 0;
    uint8_t i = 0;

    do {
        tmp[n++] = (char)('0' + (v % 10));
        v = (uint16_t)(v / 10);
    } while (v != 0);
    while (n > 0) {
        buf[i++] = tmp[--n];
    }
    buf[i] = 0;
    return i;
}

uint8_t dir_du_text(char *buf, uint8_t drive, uint8_t user) {
    uint8_t n = 0;

    buf[n++] = (char)('A' + drive);
    if (user != 0) {
        n = (uint8_t)(n + dir_num(&buf[n], user));
    }
    buf[n++] = ':';
    buf[n] = 0;
    return n;
}
