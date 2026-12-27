#include <arch/cpm.h>
#include <stdint.h>
#include <string.h>

#include "cpmdef.h"
#include "fm.h"
#include "term.h"

/*
 * What FM does to files: read a panel, copy, delete, rename, attributes.
 *
 * EVERY BDOS CALL ON A FILE IS MADE IN THAT FILE'S USER (BDOS 32), and the
 * caller's user is set again when the operation ends: the BDOS matches the
 * current user in every search, open and close.
 *
 * BDOS 30 and 23 get the FCB's type bytes only (t1-t3); the interface
 * attributes f1'-f4' of a file are cleared by ^K A and ^K R.
 *
 * >>> No BDOS 19 or 23 on an R/O file: the BDOS answers with "File R/O" and
 * >>> a warm boot, which would drop FM and the screen. The panel's list knows
 * >>> the attribute, so such a file is refused before the call.
 */

#define _FM_MSG_MAX     FM_COLS_MAX

static uint8_t _fm_src[CPM_FCB_LEN];
static uint8_t _fm_dst[CPM_FCB_LEN];
static char _fm_msg[_FM_MSG_MAX + 1];

/*
 * Selects a user area.
 *
 * @param user (I) 0-15.
 */
static void _fm_user(uint8_t user) {
    cpm_bdos(CPM_BDOS_USER, user);
}

/*
 * Makes an FCB for a file.
 *
 * @param f (O) CPM_FCB_LEN bytes.
 * @param drive (I) 0-3.
 * @param name (I) DIR_NAME_LEN bytes.
 * @param attr (I) DIR_ATTR_* bits to put into the type bytes.
 */
static void _fm_fcb(uint8_t *f, uint8_t drive, const char *name, uint8_t attr) {
    memset(f, 0, CPM_FCB_LEN);
    f[0] = (uint8_t)(drive + 1);
    memcpy(&f[1], name, DIR_NAME_LEN);
    if (attr & DIR_ATTR_RO) {
        f[CPM_FCB_TYPE] |= CPM_ATTR_BIT;
    }
    if (attr & DIR_ATTR_SYS) {
        f[CPM_FCB_TYPE + 1] |= CPM_ATTR_BIT;
    }
    if (attr & DIR_ATTR_ARC) {
        f[CPM_FCB_TYPE + 2] |= CPM_ATTR_BIT;
    }
}

/*
 * Writes "NAME.TYP" (blanks dropped) at the end of _fm_msg.
 *
 * @param name (I) DIR_NAME_LEN bytes.
 */
static void _fm_msg_name(const char *name) {
    uint8_t n = (uint8_t)strlen(_fm_msg);
    uint8_t i;

    for (i = 0; i < DIR_NAME_LEN; i++) {
        if (i == DIR_BASE_LEN) {
            _fm_msg[n++] = '.';
        }
        if (name[i] != ' ') {
            _fm_msg[n++] = name[i];
        }
    }
    _fm_msg[n] = 0;
}

/*
 * Appends text to _fm_msg.
 *
 * @param s (I) NUL terminated.
 */
static void _fm_msg_add(const char *s) {
    strcat(_fm_msg, s);
}

/*
 * Appends a number to _fm_msg.
 *
 * @param v (I) Number.
 */
static void _fm_msg_num(uint16_t v) {
    (void)dir_num(&_fm_msg[strlen(_fm_msg)], v);
}

/*
 * Appends "D[U]:" as the prompt writes it.
 *
 * @param p (I) Panel.
 */
static void _fm_msg_du(const struct fm_panel *p) {
    (void)dir_du_text(&_fm_msg[strlen(_fm_msg)], p->drive, p->user);
}

/*
 * Tells whether an operation acts on a file: the marked ones, or the one
 * under the cursor when none is marked.
 *
 * @param p (I) Panel.
 * @param i (I) Index.
 * @param marks (I) fm_marks(p).
 * @return 1 if so.
 */
static uint8_t _fm_chosen(const struct fm_panel *p, uint16_t i, uint16_t marks) {
    return (uint8_t)((marks != 0) ? (p->v[i].pad & FM_MARK) : (i == p->cur));
}

/*
 * Starts a "n files" question for an operation.
 *
 * @param verb (I) "copy", "delete".
 * @param k (I) Files.
 */
static void _fm_msg_count(const char *verb, uint16_t k) {
    _fm_msg[0] = 0;
    _fm_msg_add(verb);
    _fm_msg_add(" ");
    _fm_msg_num(k);
    _fm_msg_add((k == 1) ? " file" : " files");
}

void fm_read(struct fm_panel *p) {
    uint16_t n;
    uint8_t over;

    memset(_fm_src, 0, CPM_FCB_LEN);
    _fm_src[0] = (uint8_t)(p->drive + 1);
    memset(&_fm_src[1], CPM_WILD, DIR_NAME_LEN);
    _fm_src[CPM_FCB_EX] = CPM_WILD;
    _fm_src[CPM_FCB_S2] = CPM_WILD;
    _fm_user(p->user);
    n = dir_scan(_fm_src, p->v, p->max, &over);
    _fm_user(fm_caller);
    dir_sort(p->v, n);
    p->n = dir_fold(p->v, n);
    p->over = over;
}

/*
 * Copies one file's records, source and destination FCBs open.
 *
 * @param from (I) Source panel (its user).
 * @param to (I) Destination panel (its user).
 * @return 1 when done, 0 when the disk was full.
 */
static uint8_t _fm_copy_body(const struct fm_panel *from, const struct fm_panel *to) {
    uint16_t got;
    uint16_t k;
    uint8_t eof = 0;

    while (!eof) {
        _fm_user(from->user);
        for (got = 0; got < fm_buf_records; got++) {
            cpm_bdos(CPM_BDOS_SETDMA, (uint16_t)(fm_buf + (got * CPM_RECORD)));
            if ((uint8_t)cpm_bdos(CPM_BDOS_READ, (uint16_t)_fm_src) != 0) {
                eof = 1;
                break;
            }
        }
        _fm_user(to->user);
        for (k = 0; k < got; k++) {
            cpm_bdos(CPM_BDOS_SETDMA, (uint16_t)(fm_buf + (k * CPM_RECORD)));
            if ((uint8_t)cpm_bdos(CPM_BDOS_WRITE, (uint16_t)_fm_dst) != 0) {
                return 0;
            }
        }
    }
    return 1;
}

uint16_t fm_op_copy(struct fm_panel *from, struct fm_panel *to) {
    uint16_t marks = fm_marks(from);
    uint16_t k = 0;
    uint16_t done = 0;
    uint16_t ro = 0;
    uint16_t i;
    uint16_t j;
    uint8_t all = 0;
    uint8_t ans;
    const struct dir_entry *e;

    if (from->n == 0) {
        return 0;
    }
    if ((from->drive == to->drive) && (from->user == to->user)) {
        fm_status("both panels show the same DU:");
        return 0;
    }
    if (fm_buf_records == 0) {
        fm_status("no memory for copying");
        return 0;
    }
    /* A list cut short might not hold a file that is there: an overwrite
     * would make a second entry of the same name. */
    if (to->over) {
        fm_status("list of the other panel cut short: not copied");
        return 0;
    }
    for (i = 0; i < from->n; i++) {
        k = (uint16_t)(k + _fm_chosen(from, i, marks));
    }
    _fm_msg_count("copy", k);
    _fm_msg_add(" to ");
    _fm_msg_du(to);
    _fm_msg_add("? (Y/N)");
    if (fm_ask(_fm_msg, "YN") != 'Y') {
        fm_status(0);
        return 0;
    }

    _fm_msg[0] = 0;
    for (i = 0; i < from->n; i++) {
        if (!_fm_chosen(from, i, marks)) {
            continue;
        }
        e = &from->v[i];
        j = fm_find(to, e->name);
        if (j < to->n) {
            if (to->v[j].attr & DIR_ATTR_RO) {
                ro++;               /* counted, said at the end */
                continue;
            }
            if (!all) {
                _fm_msg[0] = 0;
                _fm_msg_name(e->name);
                _fm_msg_add(" exists, overwrite? (Y/N/A)");
                ans = fm_ask(_fm_msg, "YNA");
                _fm_msg[0] = 0;
                if (ans == 0) {
                    break;
                }
                if (ans == 'N') {
                    continue;
                }
                if (ans == 'A') {
                    all = 1;
                }
            }
        }
        _fm_msg[0] = 0;
        _fm_msg_add("copying ");
        _fm_msg_name(e->name);
        fm_status(_fm_msg);

        _fm_fcb(_fm_src, from->drive, e->name, 0);
        _fm_fcb(_fm_dst, to->drive, e->name, 0);
        _fm_user(from->user);
        if ((uint8_t)cpm_bdos(CPM_BDOS_OPEN, (uint16_t)_fm_src) == CPM_FAIL) {
            _fm_msg[0] = 0;
            _fm_msg_add("cannot open ");
            _fm_msg_name(e->name);
            break;
        }
        _fm_user(to->user);
        if (j < to->n) {
            (void)cpm_bdos(CPM_BDOS_DELETE, (uint16_t)_fm_dst);
        }
        if ((uint8_t)cpm_bdos(CPM_BDOS_MAKE, (uint16_t)_fm_dst) == CPM_FAIL) {
            _fm_msg[0] = 0;
            _fm_msg_add("directory full");
            break;
        }
        if (!_fm_copy_body(from, to)) {
            _fm_user(to->user);
            (void)cpm_bdos(CPM_BDOS_CLOSE, (uint16_t)_fm_dst);
            _fm_fcb(_fm_dst, to->drive, e->name, 0);
            (void)cpm_bdos(CPM_BDOS_DELETE, (uint16_t)_fm_dst);
            _fm_msg[0] = 0;
            _fm_msg_add("disk full, ");
            _fm_msg_name(e->name);
            _fm_msg_add(" not copied");
            break;
        }
        _fm_user(to->user);
        if ((uint8_t)cpm_bdos(CPM_BDOS_CLOSE, (uint16_t)_fm_dst) == CPM_FAIL) {
            _fm_msg[0] = 0;
            _fm_msg_add("cannot close ");
            _fm_msg_name(e->name);
            break;
        }
        done++;
        _fm_msg[0] = 0;
    }
    _fm_user(fm_caller);
    cpm_bdos(CPM_BDOS_SETDMA, CPM_DMA_DEFAULT);
    if (_fm_msg[0] == 0) {
        _fm_msg_count("copied", done);
        if (ro != 0) {
            _fm_msg_add(", R/O there kept: ");
            _fm_msg_num(ro);
        }
    }
    fm_status(_fm_msg);
    return done;
}

void fm_op_delete(struct fm_panel *p) {
    uint16_t marks = fm_marks(p);
    uint16_t k = 0;
    uint16_t done = 0;
    uint16_t ro = 0;
    uint16_t i;

    if (p->n == 0) {
        return;
    }
    if (p->over) {
        fm_status("list cut short: not deleted");
        return;
    }
    for (i = 0; i < p->n; i++) {
        k = (uint16_t)(k + _fm_chosen(p, i, marks));
    }
    _fm_msg_count("delete", k);
    _fm_msg_add("? (Y/N)");
    if (fm_ask(_fm_msg, "YN") != 'Y') {
        fm_status(0);
        return;
    }
    _fm_user(p->user);
    for (i = 0; i < p->n; i++) {
        if (!_fm_chosen(p, i, marks)) {
            continue;
        }
        if (p->v[i].attr & DIR_ATTR_RO) {
            ro++;
            continue;
        }
        _fm_fcb(_fm_src, p->drive, p->v[i].name, 0);
        if ((uint8_t)cpm_bdos(CPM_BDOS_DELETE, (uint16_t)_fm_src) != CPM_FAIL) {
            done++;
        }
    }
    _fm_user(fm_caller);
    _fm_msg_count("deleted", done);
    if (ro != 0) {
        _fm_msg_add(", R/O kept: ");
        _fm_msg_num(ro);
    }
    fm_status(_fm_msg);
}

void fm_op_rename(struct fm_panel *p) {
    char buf[FM_INPUT_MAX + 1];
    char name[DIR_NAME_LEN];
    const char *s;
    const struct dir_entry *e;
    uint8_t i;

    if (p->n == 0) {
        return;
    }
    e = &p->v[p->cur];
    if (e->attr & DIR_ATTR_RO) {
        fm_status("R/O: not renamed");
        return;
    }
    if (p->over) {
        fm_status("list cut short: not renamed");
        return;
    }
    if (!fm_input("rename to: ", buf) || (buf[0] == 0)) {
        fm_status(0);
        return;
    }
    s = buf;
    /* no wildcards, and a name the CCP can address (not ".TXT") */
    if (!dir_pattern(&s, name) || (*s != 0) || (name[0] == ' ') || (memchr(name, CPM_WILD, DIR_NAME_LEN) != 0)) {
        fm_status("bad name");
        return;
    }
    if (fm_find(p, name) < p->n) {
        fm_status("that name exists");
        return;
    }
    /* The attributes go with the name: the BDOS writes the new type bytes,
     * bit 7 and all, into the directory. */
    _fm_fcb(_fm_src, p->drive, e->name, 0);
    _fm_fcb(_fm_dst, 0, name, e->attr);
    for (i = 0; i <= DIR_NAME_LEN; i++) {
        _fm_src[CPM_FCB_NEW + i] = (i == 0) ? 0 : _fm_dst[i];
    }
    _fm_user(p->user);
    i = (uint8_t)cpm_bdos(CPM_BDOS_RENAME, (uint16_t)_fm_src);
    _fm_user(fm_caller);
    fm_status((i == CPM_FAIL) ? "not renamed" : "renamed");
}

void fm_op_attr(struct fm_panel *p) {
    uint16_t marks = fm_marks(p);
    uint16_t done = 0;
    uint16_t i;
    uint8_t bit;
    uint8_t ans;

    if (p->n == 0) {
        return;
    }
    ans = fm_ask("toggle R/O or SYS? (R/S)", "RS");
    if (ans == 0) {
        fm_status(0);
        return;
    }
    bit = (ans == 'R') ? DIR_ATTR_RO : DIR_ATTR_SYS;
    _fm_user(p->user);
    for (i = 0; i < p->n; i++) {
        if (!_fm_chosen(p, i, marks)) {
            continue;
        }
        _fm_fcb(_fm_src, p->drive, p->v[i].name, (uint8_t)(p->v[i].attr ^ bit));
        if ((uint8_t)cpm_bdos(CPM_BDOS_ATTR, (uint16_t)_fm_src) != CPM_FAIL) {
            done++;
        }
    }
    _fm_user(fm_caller);
    _fm_msg_count("attributes of", done);
    _fm_msg_add(" changed");
    fm_status(_fm_msg);
}
