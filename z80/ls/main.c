#include <arch/cpm.h>
#include <stdint.h>

#include "cpmdef.h"
#include "dir.h"
#include "ls.h"
#include "sysprop.h"
#include "work.h"

/*
 * LS -- directory listing for Z80M: name, size and attributes.
 *
 * The order is the whole program: the tail into a pattern, the user switched
 * when one was typed, one scan, the user given back, sort, fold, print.
 *
 * Giving the user back is not visible on Z80M: the crt ends with a warm
 * boot and the CCP takes the user from location 4 anyway. It is done
 * because a program must not rely on that.
 *
 * (c) 2026 Mario Latzig
 */


static char _ls_tail[CPM_TAIL_MAX + 1];
static uint8_t _ls_fcb[CPM_FCB_LEN];

int main(void) {
    const uint8_t *t = (const uint8_t *)CPM_TAIL;
    struct dir_entry *v;
    uint16_t size;
    uint16_t n;
    uint8_t len;
    uint8_t i;
    uint8_t drive;
    uint8_t user;
    uint8_t caller;
    uint8_t overflow;
    char pattern[LS_PATTERN_LEN];

    len = (t[0] > CPM_TAIL_MAX) ? CPM_TAIL_MAX : t[0];
    for (i = 0; i < len; i++) {
        _ls_tail[i] = (char)t[1 + i];
    }
    _ls_tail[len] = 0;
    if (!ls_args(_ls_tail, &drive, &user, pattern)) {
        ls_bad();
        return 0;
    }

    caller = (uint8_t)cpm_bdos(CPM_BDOS_USER, CPM_USER_GET);
    if (drive == LS_SAME) {
        drive = (uint8_t)cpm_bdos(CPM_BDOS_GETDSK, 0);
    }
    if (user == LS_SAME) {
        user = caller;
    }

    for (i = 0; i < CPM_FCB_LEN; i++) {
        _ls_fcb[i] = 0;
    }
    _ls_fcb[0] = (uint8_t)(drive + 1);
    for (i = 0; i < LS_PATTERN_LEN; i++) {
        _ls_fcb[1 + i] = (uint8_t)pattern[i];
    }
    /* Every extent and every module: a file over 512 KB has entries with
     * S2 > 0, and they are the same file. */
    _ls_fcb[CPM_FCB_EX] = CPM_WILD;
    _ls_fcb[CPM_FCB_S2] = CPM_WILD;

    v = (struct dir_entry *)work_get(&size);
    size = (uint16_t)(size / sizeof(struct dir_entry));

    if (user != caller) {
        cpm_bdos(CPM_BDOS_USER, user);
    }
    n = dir_scan(_ls_fcb, v, size, &overflow);
    if (user != caller) {
        cpm_bdos(CPM_BDOS_USER, caller);
    }

    dir_sort(v, n);
    n = dir_fold(v, n);

    /* COLS not set is the narrowest line (0 -> 30); ROWS not set is no
     * pager, which 0 must not mean: ROWS=0 is a value, and below 4. */
    ls_print(v, n, drive, user, ls_width(sysprop_num("COLS", 0)),
             ls_rows(sysprop_num("ROWS", SYSPROP_NONE)));

    if (overflow) {
        ls_overflow(size);
    }
    return 0;
}
