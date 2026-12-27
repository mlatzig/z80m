#include <stdint.h>

#include "ls.h"
#include "sysprop.h"

/*
 * The width a line may take and the rows of a page, out of COLS and ROWS.
 * No CP/M calls, so the host tests it. The line itself is dir_line()
 * (z80/lib/dirline.c), shared with FM.
 */

uint8_t ls_rows(uint16_t rows) {
    if (rows == SYSPROP_NONE) {
        return 0;
    }
    if (rows < LS_ROWS_MIN) {
        return LS_ROWS_MIN;
    }
    return (uint8_t)rows;
}

uint8_t ls_width(uint16_t cols) {
    if (cols < LS_COLS_MIN) {
        return LS_COLS_MIN;
    }
    if (cols > LS_COLS_MAX) {
        return LS_COLS_MAX;
    }
    return (uint8_t)cols;
}
