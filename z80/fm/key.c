#include <stdint.h>

#include "fm.h"
#include "term.h"

/*
 * Keys: the WordStar diamond and ^K commands, and the ANSI keys of a PC
 * terminal. No CP/M calls, so the host tests it: the bytes come from a
 * function, the console on the board and a queue on the host.
 *
 * ESC ALONE OR A SEQUENCE. A terminal sends an arrow as ESC [ A (or ESC O A
 * in application mode) within about a millisecond, a person pressing ESC
 * sends nothing after it. So after ESC the next byte is polled for a while
 * (_FM_ESC_POLLS polls, about 20 ms of BDOS calls on the board); nothing
 * means ESC. A sequence FM does not know is read to its final byte and
 * dropped, so its tail does not turn into commands.
 */

#define _FM_CTRL_E      0x05
#define _FM_TAB         0x09
#define _FM_CTRL_K      0x0B
#define _FM_CTRL_R      0x12
#define _FM_CTRL_X      0x18
#define _FM_CTRL_BITS   0x40    /* ^C + this = 'C' */
#define _FM_FINAL_FIRST 0x40    /* a CSI sequence ends with $40-$7E */
#define _FM_FINAL_LAST  0x7E
#define _FM_SEQ_MAX     8       /* bytes read at most before giving up */
#define _FM_ESC_POLLS   400
#define _FM_NUM_BAD     0xFF

/*
 * Polls for the next byte of a sequence.
 *
 * @param poll (I) Byte source, 0 when none.
 * @return The byte, 0 when none came in time.
 */
static uint8_t _fm_next(fm_get_t poll) {
    uint16_t i;
    uint8_t c;

    for (i = 0; i < _FM_ESC_POLLS; i++) {
        c = poll();
        if (c != 0) {
            return c;
        }
    }
    return 0;
}

/*
 * The second key of ^K, case-free: C, c and ^C are one.
 *
 * >>> A local, not the parameter: sdcc (z88dk, -SO3) dropped the two
 * >>> assignments to the parameter and switched on the key as it came, so
 * >>> ^K c did nothing on the board while the host test passed.
 *
 * @param key (I) The key.
 * @return FM_K_*.
 */
static uint8_t _fm_ctrl_k(uint8_t key) {
    uint8_t c = key;

    if (c < ' ') {
        c = (uint8_t)(c | _FM_CTRL_BITS);
    }
    c = (uint8_t)dir_upper((char)c);
    switch (c) {
    case 'C':
        return FM_K_COPY;
    case 'D':
        return FM_K_DEL;
    case 'R':
        return FM_K_REN;
    case 'A':
        return FM_K_ATTR;
    case 'F':
        return FM_K_FIND;
    case 'U':
        return FM_K_DU;
    case 'E':
        return FM_K_READ;
    case 'Q':
        return FM_K_QUIT;
    default:
        return FM_K_NONE;
    }
}

/*
 * After ESC: an arrow, PgUp/PgDn, ESC alone, or a sequence to drop.
 *
 * @param poll (I) Byte source, 0 when none.
 * @return FM_K_*.
 */
static uint8_t _fm_escape(fm_get_t poll) {
    uint8_t c = _fm_next(poll);
    uint8_t num = 0;
    uint8_t i;

    if (c == 0) {
        return FM_K_ESC;
    }
    if ((c != '[') && (c != 'O')) {
        return FM_K_NONE;
    }
    for (i = 0; i < _FM_SEQ_MAX; i++) {
        c = _fm_next(poll);
        if (c == 0) {
            return FM_K_NONE;
        }
        if ((c >= _FM_FINAL_FIRST) && (c <= _FM_FINAL_LAST)) {
            break;
        }
        if ((c >= '0') && (c <= '9') && (num != _FM_NUM_BAD)) {
            num = (uint8_t)((num * 10) + (c - '0'));
        } else {
            num = _FM_NUM_BAD;      /* ';' and the like: a sequence FM does not use */
        }
    }
    if ((num == 0) && (c == 'A')) {
        return FM_K_UP;
    }
    if ((num == 0) && (c == 'B')) {
        return FM_K_DOWN;
    }
    if ((num == 5) && (c == '~')) {
        return FM_K_PGUP;
    }
    if ((num == 6) && (c == '~')) {
        return FM_K_PGDN;
    }
    return FM_K_NONE;
}

uint8_t fm_key(fm_get_t wait, fm_get_t poll) {
    uint8_t c = wait();

    switch (c) {
    case _FM_CTRL_E:
        return FM_K_UP;
    case _FM_CTRL_X:
        return FM_K_DOWN;
    case _FM_CTRL_R:
        return FM_K_PGUP;
    case TERM_CTRL_C:
        return FM_K_PGDN;
    case _FM_TAB:
        return FM_K_TAB;
    case ' ':
        return FM_K_MARK;
    case _FM_CTRL_K:
        c = wait();
        return (c == TERM_ESC) ? FM_K_NONE : _fm_ctrl_k(c);
    case TERM_ESC:
        return _fm_escape(poll);
    default:
        return FM_K_NONE;
    }
}
