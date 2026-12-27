#include <stdint.h>

#include "ls.h"
#include "term.h"

/*
 * The listing on the console: the lines, the pager, the sum line.
 *
 * >>> OUTPUT AND KEYS GO THROUGH BDOS 6 (term.c), NOT BDOS 2:
 * >>> DRI's BDOS 2 keeps any key but ^S in its one-character buffer and then
 * >>> stops looking, and a bare ^C never stops it. LS looks for a key itself
 * >>> between two lines: ^S holds until the next key, ^C (also after ^S)
 * >>> ends the list, anything else is dropped. The sum line follows a ^C,
 * >>> and LS ends normally.
 */

#define _LS_MORE        "-- more --"
#define _LS_MORE_LEN    (sizeof(_LS_MORE) - 1)

static char _ls_line[LS_COLS_MAX + 1];

/*
 * Looks for a key between two lines: ^S holds until the next key, ^C ends.
 *
 * @return 0 when the list is to end.
 */
static uint8_t _ls_poll(void) {
    uint8_t c = term_key();

    if (c == TERM_CTRL_S) {
        c = term_wait();
    }
    return (uint8_t)(c != TERM_CTRL_C);
}

/*
 * Holds the page: "-- more --" until a key, then the prompt erased.
 *
 * @return 0 when the key was ^C.
 */
static uint8_t _ls_more(void) {
    uint8_t c;
    uint8_t i;

    term_puts(_LS_MORE);
    c = term_wait();
    term_putc('\r');
    for (i = 0; i < _LS_MORE_LEN; i++) {
        term_putc(' ');
    }
    term_putc('\r');
    return (uint8_t)(c != TERM_CTRL_C);
}

void ls_print(const struct dir_entry *v, uint16_t n, uint8_t drive, uint8_t user, uint8_t width, uint8_t rows) {
    uint16_t kb = 0;
    uint16_t i;
    uint8_t line = 0;
    uint8_t page = (uint8_t)(rows - LS_ROWS_KEPT);

    for (i = 0; i < n; i++) {
        if ((rows != 0) && (line == page)) {
            if (!_ls_more()) {
                break;
            }
            line = 0;
        } else if (!_ls_poll()) {
            break;
        }
        (void)dir_line(&v[i], width, _ls_line);
        term_puts(_ls_line);
        term_crlf();
        line++;
    }

    /* Over all files, not only the ones shown before a ^C. */
    for (i = 0; i < n; i++) {
        kb = (uint16_t)(kb + dir_kb(v[i].records));
    }

    /* "B3:" as the prompt writes it, "B:" for user 0. */
    (void)dir_du_text(_ls_line, drive, user);
    term_puts(_ls_line);
    term_putc(' ');
    term_num(n);
    term_puts((n == 1) ? " file, " : " files, ");
    term_num(kb);
    term_putc('K');
    term_crlf();
}

void ls_overflow(uint16_t max) {
    term_puts("more than ");
    term_num(max);
    term_puts(" entries, list is short");
    term_crlf();
}

void ls_bad(void) {
    term_puts("LS: bad argument");
    term_crlf();
}
