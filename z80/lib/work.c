#include <stdint.h>

#include "work.h"

/*
 * From the end of everything the program uses to the address at $0006 (the
 * BDOS entry, the top of the TPA), less the stack. That is how CP/M programs
 * have always sized their workspace.
 *
 * The end is __BSS_END_tail, the end of all BSS sections: FM
 * took __BSS_UNINITIALIZED_head, which is the same address only as long as
 * nothing is placed in that last section.
 */

/* The linker's symbol. sdcc prefixes a C name with one underscore, so the C
 * spelling of __BSS_END_tail is one underscore short of it. */
extern uint8_t _BSS_END_tail[];

#define _WORK_TOP   0x0006      /* holds the BDOS entry, the top of the TPA */

void *work_get(uint16_t *size) {
    uint16_t top = *(const uint16_t *)_WORK_TOP;
    uint16_t start = (uint16_t)_BSS_END_tail;

    if (top <= (uint16_t)(start + WORK_STACK)) {
        *size = 0;
        return 0;
    }
    *size = (uint16_t)(top - WORK_STACK - start);
    return _BSS_END_tail;
}
