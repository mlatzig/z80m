#include <stdint.h>
#include <string.h>

#include "fm.h"

/*
 * The screen's cut and a panel's cursor, scroll and marks. No CP/M calls,
 * so the host tests it.
 */

void fm_geom(uint16_t cols, uint16_t rows, struct fm_geom *g) {
    if (cols == 0) {
        cols = FM_COLS_NONE;
    } else if (cols < FM_COLS_MIN) {
        cols = FM_COLS_MIN;
    } else if (cols > FM_COLS_MAX) {
        cols = FM_COLS_MAX;
    }
    if (rows == 0) {
        rows = FM_ROWS_NONE;
    } else if (rows < FM_ROWS_MIN) {
        rows = FM_ROWS_MIN;
    } else if (rows > FM_ROWS_MAX) {
        rows = FM_ROWS_MAX;
    }
    g->width = (uint8_t)cols;
    g->height = (uint8_t)rows;
    g->panel = (uint8_t)((cols - 1) / 2);
    /* One column of the panel is the mark before the entry. */
    g->entry = (uint8_t)(g->panel - 1);
    if (g->entry > DIR_LINE_MAX) {
        g->entry = DIR_LINE_MAX;
    }
    g->list = (uint8_t)(rows - FM_ROWS_KEPT);
}

void fm_move(struct fm_panel *p, int16_t delta, uint8_t list) {
    int16_t cur = (int16_t)p->cur + delta;

    if (p->n == 0) {
        p->cur = 0;
        p->top = 0;
        return;
    }
    if (cur < 0) {
        cur = 0;
    }
    if (cur >= (int16_t)p->n) {
        cur = (int16_t)(p->n - 1);
    }
    p->cur = (uint16_t)cur;
    if (p->cur < p->top) {
        p->top = p->cur;
    }
    if (p->cur >= (uint16_t)(p->top + list)) {
        p->top = (uint16_t)(p->cur - list + 1);
    }
}

void fm_toggle(struct fm_panel *p) {
    if (p->n != 0) {
        p->v[p->cur].pad = (uint8_t)(p->v[p->cur].pad ^ FM_MARK);
    }
}

void fm_mark_all(struct fm_panel *p, const char *pattern) {
    uint16_t i;

    for (i = 0; i < p->n; i++) {
        if ((pattern != 0) && dir_match(pattern, p->v[i].name)) {
            p->v[i].pad = (uint8_t)(p->v[i].pad | FM_MARK);
        } else {
            p->v[i].pad = (uint8_t)(p->v[i].pad & (uint8_t)~FM_MARK);
        }
    }
}

uint16_t fm_marks(const struct fm_panel *p) {
    uint16_t i;
    uint16_t m = 0;

    for (i = 0; i < p->n; i++) {
        if (p->v[i].pad & FM_MARK) {
            m++;
        }
    }
    return m;
}

uint16_t fm_find(const struct fm_panel *p, const char *name) {
    uint16_t i;

    for (i = 0; i < p->n; i++) {
        if (memcmp(p->v[i].name, name, DIR_NAME_LEN) == 0) {
            return i;
        }
    }
    return p->n;
}

void fm_reselect(struct fm_panel *p, const char *name, uint16_t cur, uint8_t list) {
    uint16_t i = fm_find(p, name);

    p->cur = (i < p->n) ? i : cur;
    /* A list that shrank: no blank rows while files sit above the view. */
    if ((uint16_t)(p->top + list) > p->n) {
        p->top = (p->n > list) ? (uint16_t)(p->n - list) : 0;
    }
    fm_move(p, 0, list);
}
