#include <arch/cpm.h>
#include <stdint.h>

#include "cpmdef.h"
#include "dir.h"
#include "term.h"

/*
 * BDOS 6 output and input, and the few ANSI sequences FM needs.
 */

void term_putc(char c) {
    cpm_bdos(CPM_BDOS_DCIO, (uint8_t)c);
}

void term_puts(const char *s) {
    while (*s != 0) {
        term_putc(*s++);
    }
}

void term_num(uint16_t v) {
    char buf[6];

    (void)dir_num(buf, v);
    term_puts(buf);
}

void term_crlf(void) {
    term_putc(TERM_CR);
    term_putc(TERM_LF);
}

uint8_t term_key(void) {
    return (uint8_t)cpm_bdos(CPM_BDOS_DCIO, CPM_DCIO_INPUT);
}

uint8_t term_wait(void) {
    uint8_t c;

    do {
        c = term_key();
    } while (c == 0);
    return c;
}

/*
 * Writes the CSI introducer, ESC [.
 */
static void _term_csi(void) {
    term_putc(TERM_ESC);
    term_putc('[');
}

void term_at(uint8_t row, uint8_t col) {
    _term_csi();
    term_num(row);
    term_putc(';');
    term_num(col);
    term_putc('H');
}

void term_inverse(uint8_t on) {
    _term_csi();
    term_putc(on ? '7' : '0');
    term_putc('m');
}

void term_cls(void) {
    _term_csi();
    term_puts("2J");
    term_at(1, 1);
}

void term_eol(void) {
    _term_csi();
    term_putc('K');
}
