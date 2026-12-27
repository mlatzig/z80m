#include <stdint.h>

#include "ls.h"

/*
 * The command tail: [D[U]:][pattern], one word. No CP/M calls, so the host
 * tests it. The prefix and the name rules are z80/lib/dirname.c, shared with
 * FM; what is LS's own is the word around them.
 *
 * READ HERE AND NOT FROM THE FCB AT $5C. The CCP puts the drive of "B3:" into
 * that FCB but gives a transient program the caller's user, so a
 * user typed after the program name only exists in the tail.
 */

uint8_t ls_args(const char *tail, uint8_t *drive, uint8_t *user, char *pattern) {
    const char *s = tail;
    const char *p;
    uint8_t n;

    *drive = LS_SAME;
    *user = LS_SAME;

    while (*s == ' ') {
        s++;
    }

    /* A prefix: a colon in the word. dir_du() also takes a prefix without
     * one (FM_LEFT=B3), so the colon is checked here. */
    p = s;
    while ((*p != 0) && (*p != ' ') && (*p != ':')) {
        p++;
    }
    if (*p == ':') {
        n = dir_du(s, drive, user);
        if ((n == 0) || (s[n - 1] != ':')) {
            return 0;
        }
        s += n;
    }

    /* The pattern; nothing given is all files. */
    if ((*s == 0) || (*s == ' ')) {
        for (n = 0; n < LS_PATTERN_LEN; n++) {
            pattern[n] = '?';
        }
    } else if (!dir_pattern(&s, pattern)) {
        return 0;
    }

    /* One word, then only blanks. */
    while (*s == ' ') {
        s++;
    }
    return (uint8_t)(*s == 0);
}
