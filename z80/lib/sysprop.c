/* __Z80 BEFORE z80.h, or the header declares nothing (it is guarded by the
 * target macro, which this build does not set by itself). */
#ifndef __Z80
#define __Z80 1
#endif
#include <stdint.h>
#include <z80.h>

#include "sysprop.h"

/*
 * Property access over IOREQ $1A: the CCP's expansion, asked for one name.
 *
 * The line "%NAME" goes into the scratchpad, OUT $1A,$00 expands it, IN $1A
 * says whether that worked, and the line comes back. The CCP leaves an
 * unknown name as typed, so "%NAME" coming back unchanged is "not set" -- the
 * one case where the answer and the question are the same bytes.
 *
 * >>> A value of "%NAME" itself (a property ROWS=%ROWS) also reads as "not
 * >>> set". The expansion has no second pass, so that is what it is.
 */

#define _SYSPROP_PORT       0x1A    /* ioreq.h IOREQ_PORT_PROPS */
#define _SYSPROP_EXPAND     0x00    /* IOREQ_PROPS_ACT_EXPAND */
#define _SYSPROP_OK         0x00    /* IOREQ_PROPS_OK */
#define _SYSPROP_SCRATCH    0x80    /* scratchpad ports $80-$FF */
#define _SYSPROP_MARK       '%'

uint8_t sysprop_get(const char *name, char *value) {
    uint8_t i;
    uint8_t n;
    uint8_t c;

    z80_outp(_SYSPROP_SCRATCH, _SYSPROP_MARK);
    for (n = 0; name[n] != 0; n++) {
        z80_outp((uint16_t)(_SYSPROP_SCRATCH + 1 + n), (uint8_t)name[n]);
    }
    z80_outp((uint16_t)(_SYSPROP_SCRATCH + 1 + n), 0);

    z80_outp(_SYSPROP_PORT, _SYSPROP_EXPAND);
    if (z80_inp(_SYSPROP_PORT) != _SYSPROP_OK) {
        return 0;
    }

    /* Still "%NAME" and its NUL: the name is unknown. */
    if (z80_inp(_SYSPROP_SCRATCH) == _SYSPROP_MARK) {
        for (i = 0; i < n; i++) {
            if (z80_inp((uint16_t)(_SYSPROP_SCRATCH + 1 + i)) != (uint8_t)name[i]) {
                break;
            }
        }
        if ((i == n) && (z80_inp((uint16_t)(_SYSPROP_SCRATCH + 1 + n)) == 0)) {
            return 0;
        }
    }

    for (i = 0; i < SYSPROP_VALUE_MAX; i++) {
        c = z80_inp((uint16_t)(_SYSPROP_SCRATCH + i));
        if (c == 0) {
            break;
        }
        value[i] = (char)c;
    }
    value[i] = 0;
    return 1;
}

uint16_t sysprop_num(const char *name, uint16_t none) {
    char value[SYSPROP_VALUE_MAX + 1];

    if (!sysprop_get(name, value)) {
        return none;
    }
    return sysprop_parse(value, none);
}
