#include <stdint.h>

#include "fm.h"
#include "term.h"

/*
 * Input in the status line: a short line, or one key out of a few.
 *
 * ESC cancels. An arrow key pressed instead sends ESC [ A: what follows the
 * ESC is drained for a moment, so it does not arrive as commands later.
 */

#define _FM_FIRST       ' '
#define _FM_LAST        '~'
#define _FM_DRAIN_POLLS 400

/*
 * Drops what a terminal sends after an ESC.
 */
static void _fm_drain(void) {
    uint16_t i;

    for (i = 0; i < _FM_DRAIN_POLLS; i++) {
        (void)term_key();
    }
}

uint8_t fm_input(const char *label, char *buf) {
    uint8_t n = 0;
    uint8_t c;

    fm_status(label);
    for (;;) {
        c = term_wait();
        if (c == TERM_CR) {
            buf[n] = 0;
            return 1;
        }
        if (c == TERM_ESC) {
            _fm_drain();
            fm_status(0);
            return 0;
        }
        if (((c == TERM_BS) || (c == TERM_DEL)) && (n > 0)) {
            n--;
            term_putc(TERM_BS);
            term_putc(' ');
            term_putc(TERM_BS);
        } else if ((c >= _FM_FIRST) && (c <= _FM_LAST) && (n < FM_INPUT_MAX)) {
            buf[n++] = (char)c;
            term_putc((char)c);
        }
    }
}

uint8_t fm_ask(const char *label, const char *keys) {
    const char *k;
    uint8_t c;

    fm_status(label);
    for (;;) {
        c = term_wait();
        if (c == TERM_ESC) {
            _fm_drain();
            return 0;
        }
        c = (uint8_t)dir_upper((char)c);
        for (k = keys; *k != 0; k++) {
            if ((uint8_t)*k == c) {
                return c;
            }
        }
    }
}
