#include <arch/cpm.h>
#include <stdint.h>
#include <string.h>

#include "cpmdef.h"
#include "dir.h"
#include "fm.h"
#include "sysprop.h"
#include "term.h"
#include "work.h"

/*
 * FM -- two panels over the drives of Z80M.
 *
 * Start: the screen's size and the panels' DU: from the properties, the
 * workspace split into two lists and the copy buffer, both lists read. Then
 * one loop over the keys, and one way out: attributes off, screen cleared,
 * the caller's user back.
 *
 * (c) 2026 Mario Latzig
 */

#define _FM_BUF_MIN     2048    /* bytes kept for the copy buffer at least */
#define _FM_LIST_MIN    16      /* entries a panel holds at least */

struct fm_geom fm_g;
struct fm_panel fm_p[FM_PANELS];
uint8_t fm_active;
uint8_t *fm_buf;
uint16_t fm_buf_records;
uint8_t fm_caller;

/*
 * A panel's DU: from a property (FM_LEFT=B3, FM_RIGHT=C); a bare letter is
 * user 0. Unset or bad: the current DU:.
 *
 * @param p (O) Panel: drive and user.
 * @param name (I) The property.
 */
static void _fm_start_du(struct fm_panel *p, const char *name) {
    char value[SYSPROP_VALUE_MAX + 1];
    uint8_t drive;
    uint8_t user;

    p->drive = (uint8_t)cpm_bdos(CPM_BDOS_GETDSK, 0);
    p->user = fm_caller;
    if (sysprop_get(name, value) && (value[0] != 0) && (dir_du(value, &drive, &user) == strlen(value))) {
        p->drive = drive;
        p->user = (user == DIR_SAME) ? 0 : user;
    }
}

/*
 * Reads again the panels that show the DU: of panel `of` and keeps their
 * cursors on the same file. Only those: a scan reads the whole directory of a drive, 256
 * records, about a second on the board.
 *
 * @param of (I) The panel whose DU: changed; FM_PANELS for both.
 */
static void _fm_reread(uint8_t of) {
    char name[DIR_NAME_LEN];
    struct fm_panel *p;
    uint16_t cur;
    uint8_t side;

    for (side = 0; side < FM_PANELS; side++) {
        p = &fm_p[side];
        if ((of != FM_PANELS) && ((p->drive != fm_p[of].drive) || (p->user != fm_p[of].user))) {
            continue;
        }
        memset(name, 0, DIR_NAME_LEN);
        if (p->n != 0) {
            memcpy(name, p->v[p->cur].name, DIR_NAME_LEN);
        }
        cur = p->cur;
        fm_read(p);
        fm_reselect(p, name, cur, fm_g.list);
        fm_draw_panel(side);
    }
}

/*
 * Moves the cursor of the active panel and redraws what changed.
 *
 * @param delta (I) Files to move.
 */
static void _fm_step(int16_t delta) {
    struct fm_panel *p = &fm_p[fm_active];
    uint16_t old = p->cur;
    uint16_t top = p->top;

    fm_move(p, delta, fm_g.list);
    if (p->top != top) {
        fm_draw_panel(fm_active);
    } else if (p->cur != old) {
        fm_draw_row(fm_active, old);
        fm_draw_row(fm_active, p->cur);
    }
}

/*
 * ^K F: marks the files matching a pattern; an empty one clears the marks.
 */
static void _fm_find(void) {
    char buf[FM_INPUT_MAX + 1];
    char pattern[DIR_NAME_LEN];
    const char *s;

    if (!fm_input("mark pattern: ", buf)) {
        return;
    }
    if (buf[0] == 0) {
        fm_mark_all(&fm_p[fm_active], 0);
    } else {
        s = buf;
        if (!dir_pattern(&s, pattern) || (*s != 0)) {
            fm_status("bad pattern");
            return;
        }
        fm_mark_all(&fm_p[fm_active], pattern);
    }
    fm_draw_panel(fm_active);
    fm_status(0);
}

/*
 * ^K U: another DU: for the active panel; a bare letter is user 0.
 */
static void _fm_du(void) {
    char buf[FM_INPUT_MAX + 1];
    struct fm_panel *p = &fm_p[fm_active];
    uint8_t drive;
    uint8_t user;

    if (!fm_input("DU: ", buf)) {
        return;
    }
    if ((buf[0] == 0) || (dir_du(buf, &drive, &user) != strlen(buf))) {
        fm_status("bad DU:");
        return;
    }
    p->drive = drive;
    p->user = (user == DIR_SAME) ? 0 : user;
    fm_read(p);
    p->cur = 0;
    p->top = 0;
    fm_draw_panel(fm_active);
    fm_status(0);
}

int main(void) {
    uint8_t *w;
    uint16_t size;
    uint16_t per;
    uint8_t side;
    uint8_t k;

    fm_caller = (uint8_t)cpm_bdos(CPM_BDOS_USER, CPM_USER_GET);
    fm_geom(sysprop_num("COLS", 0), sysprop_num("ROWS", 0), &fm_g);
    _fm_start_du(&fm_p[FM_LEFT], "FM_LEFT");
    _fm_start_du(&fm_p[FM_RIGHT], "FM_RIGHT");

    /* Two lists of up to FM_PANEL_MAX entries, the rest is the buffer. */
    w = (uint8_t *)work_get(&size);
    if (size < (uint16_t)(_FM_BUF_MIN + (FM_PANELS * _FM_LIST_MIN * sizeof(struct dir_entry)))) {
        term_puts("FM: not enough memory");
        term_crlf();
        return 0;
    }
    per = (uint16_t)((size - _FM_BUF_MIN) / (FM_PANELS * sizeof(struct dir_entry)));
    if (per > FM_PANEL_MAX) {
        per = FM_PANEL_MAX;
    }
    for (side = 0; side < FM_PANELS; side++) {
        fm_p[side].v = (struct dir_entry *)(w + (side * per * sizeof(struct dir_entry)));
        fm_p[side].max = per;
        fm_read(&fm_p[side]);
    }
    fm_buf = w + (FM_PANELS * per * sizeof(struct dir_entry));
    fm_buf_records = (uint16_t)((size - (FM_PANELS * per * sizeof(struct dir_entry))) / CPM_RECORD);

    fm_active = FM_LEFT;
    fm_draw_all();
    for (;;) {
        k = fm_key(term_wait, term_key);
        switch (k) {
        case FM_K_UP:
            _fm_step(-1);
            break;
        case FM_K_DOWN:
            _fm_step(1);
            break;
        case FM_K_PGUP:
            _fm_step((int16_t)-fm_g.list);
            break;
        case FM_K_PGDN:
            _fm_step((int16_t)fm_g.list);
            break;
        case FM_K_TAB:
            side = fm_active;
            fm_active = (uint8_t)(fm_active ^ 1);
            fm_draw_row(side, fm_p[side].cur);
            fm_draw_row(fm_active, fm_p[fm_active].cur);
            break;
        case FM_K_MARK:
            fm_toggle(&fm_p[fm_active]);
            fm_draw_row(fm_active, fm_p[fm_active].cur);
            _fm_step(1);
            break;
        case FM_K_COPY:
            /* the copied files are no longer marked (as Norton Commander);
             * a cancelled copy keeps the marks. The source's
             * list itself did not change. */
            if (fm_op_copy(&fm_p[fm_active], &fm_p[fm_active ^ 1]) != 0) {
                fm_mark_all(&fm_p[fm_active], 0);
                fm_draw_panel(fm_active);
                _fm_reread((uint8_t)(fm_active ^ 1));
            }
            break;
        case FM_K_DEL:
            fm_op_delete(&fm_p[fm_active]);
            _fm_reread(fm_active);
            break;
        case FM_K_REN:
            fm_op_rename(&fm_p[fm_active]);
            _fm_reread(fm_active);
            break;
        case FM_K_ATTR:
            fm_op_attr(&fm_p[fm_active]);
            _fm_reread(fm_active);
            break;
        case FM_K_FIND:
            _fm_find();
            break;
        case FM_K_DU:
            _fm_du();
            break;
        case FM_K_READ:
            _fm_reread(FM_PANELS);
            fm_status(0);
            break;
        case FM_K_QUIT:
            term_inverse(0);
            term_cls();
            cpm_bdos(CPM_BDOS_USER, fm_caller);
            return 0;
        default:
            break;
        }
    }
}
