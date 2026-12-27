#include <stdint.h>

#include "fm.h"
#include "term.h"

/*
 * The screen: the heads in row 1, the files below, a '|' between the
 * panels, the status line at the bottom.
 *
 * A cursor step rewrites two rows and nothing else (the old one plain, the
 * new one inverse); only a scroll or a new list redraws a panel. The status
 * line never reaches the last column, where a terminal would scroll.
 */

#define _FM_HEAD_ROW    1
#define _FM_LIST_ROW    2
#define _FM_SEP         '|'
#define _FM_MARKED      '*'

static char _fm_line[FM_COLS_MAX + 1];

/*
 * The first column of a panel.
 *
 * @param side (I) FM_LEFT or FM_RIGHT.
 * @return Column, 1-based.
 */
static uint8_t _fm_col(uint8_t side) {
    return (uint8_t)((side == FM_LEFT) ? 1 : (fm_g.panel + 2));
}

/*
 * Writes _fm_line from position len on as blanks up to the panel's width,
 * then the line.
 *
 * @param len (I) Characters already in _fm_line.
 */
static void _fm_out(uint8_t len) {
    while (len < fm_g.panel) {
        _fm_line[len++] = ' ';
    }
    _fm_line[len] = 0;
    term_puts(_fm_line);
}

/*
 * Puts a string into _fm_line.
 *
 * @param at (I) Where.
 * @param s (I) NUL terminated.
 * @return The position after it.
 */
static uint8_t _fm_put_str(uint8_t at, const char *s) {
    while ((*s != 0) && (at < fm_g.panel)) {
        _fm_line[at++] = *s++;
    }
    return at;
}

/*
 * Puts a number into _fm_line.
 *
 * @param at (I) Where.
 * @param v (I) Number.
 * @return The position after it.
 */
static uint8_t _fm_put_num(uint8_t at, uint16_t v) {
    char buf[6];

    (void)dir_num(buf, v);
    return _fm_put_str(at, buf);
}

/*
 * Draws a panel's head: "B3: 12 files 148K", as the prompt writes the DU:.
 *
 * @param side (I) FM_LEFT or FM_RIGHT.
 */
static void _fm_head(uint8_t side) {
    const struct fm_panel *p = &fm_p[side];
    uint16_t kb = 0;
    uint16_t i;
    uint8_t at = 0;

    for (i = 0; i < p->n; i++) {
        kb = (uint16_t)(kb + dir_kb(p->v[i].records));
    }
    at = (uint8_t)dir_du_text(_fm_line, p->drive, p->user);
    at = _fm_put_str(at, " ");
    at = _fm_put_num(at, p->n);
    at = _fm_put_str(at, (p->n == 1) ? " file " : " files ");
    at = _fm_put_num(at, kb);
    at = _fm_put_str(at, "K");
    if (p->over) {
        at = _fm_put_str(at, " (list short)");
    }
    term_inverse(0);
    term_at(_FM_HEAD_ROW, _fm_col(side));
    _fm_out(at);
}

void fm_draw_row(uint8_t side, uint16_t index) {
    const struct fm_panel *p = &fm_p[side];
    uint8_t len = 0;
    uint8_t inv;

    if ((index < p->top) || (index >= (uint16_t)(p->top + fm_g.list))) {
        return;
    }
    if (index < p->n) {
        _fm_line[0] = (p->v[index].pad & FM_MARK) ? _FM_MARKED : ' ';
        len = (uint8_t)(1 + dir_line(&p->v[index], fm_g.entry, &_fm_line[1]));
    }
    inv = (uint8_t)((side == fm_active) && (index == p->cur) && (p->n != 0));
    term_at((uint8_t)(_FM_LIST_ROW + (index - p->top)), _fm_col(side));
    if (inv) {
        term_inverse(1);
    }
    _fm_out(len);
    if (inv) {
        term_inverse(0);
    }
}

void fm_draw_panel(uint8_t side) {
    uint8_t r;

    _fm_head(side);
    for (r = 0; r < fm_g.list; r++) {
        fm_draw_row(side, (uint16_t)(fm_p[side].top + r));
    }
}

void fm_status(const char *s) {
    uint8_t n = 0;

    term_inverse(0);
    term_at(fm_g.height, 1);
    if (s != 0) {
        while ((*s != 0) && (n < (uint8_t)(fm_g.width - 1))) {
            term_putc(*s++);
            n++;
        }
    }
    term_eol();
}

void fm_draw_all(void) {
    uint8_t r;

    term_inverse(0);
    term_cls();
    for (r = _FM_HEAD_ROW; r < fm_g.height; r++) {
        term_at(r, (uint8_t)(fm_g.panel + 1));
        term_putc(_FM_SEP);
    }
    fm_draw_panel(FM_LEFT);
    fm_draw_panel(FM_RIGHT);
    fm_status(0);
}
