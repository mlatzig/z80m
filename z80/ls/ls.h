/*
 * LS -- a directory listing for Z80M: name, size and attributes.
 *
 * WHAT DIR LEAVES OUT: the size of a file, its attributes, and the SYS files.
 * One entry per line, sorted by name:
 *
 *     NAME    .TYP nnnnK R/O SYS ARC
 *
 * Thirty characters. No date column: Z80M has no clock and no stamp port.
 *
 * THE TERMINAL'S SIZE COMES FROM THE PROPERTIES ROWS AND COLS (property store,
 * read over $1A). They describe the terminal, for every tool; what LS makes
 * of them is LS's own business and lives here as constants:
 *
 * - COLS moves the size and the attribute slots right, so they end at column
 *   COLS -- but never past LS_COLS_MAX. On an 80-column terminal a line
 *   stretched to 80 puts the size too far from its name to read across.
 * - ROWS turns the pager on: ROWS - 2 entries a page, the two rows left for
 *   "-- more --" (or the sum line) and the prompt. Without ROWS the list runs
 *   through; ^S holds it and ^C ends it (print.c reads the keys itself).
 */
#ifndef LS_H
#define LS_H

#include <stdint.h>

#include "dir.h"

/* The line (dir_line): 12 of name, a blank, 5 of size, 3 x (blank + 3). */
#define LS_ENTRY_WIDTH  DIR_LINE_MIN

/* The width LS uses, out of COLS: at least the entry, at most 50. */
#define LS_COLS_MIN     LS_ENTRY_WIDTH
#define LS_COLS_MAX     DIR_LINE_MAX

/* Rows not shown as entries: "-- more --" or the sum line, and the prompt. */
#define LS_ROWS_KEPT    2

/* At least two entries a page, so a page is more than its prompt. */
#define LS_ROWS_MIN     (LS_ROWS_KEPT + 2)

/* ls_args: no drive or no user typed, the caller's stands. */
#define LS_SAME         DIR_SAME

/* Bytes of the name pattern: 8 + 3, as in an FCB. */
#define LS_PATTERN_LEN  DIR_NAME_LEN

/*
 * The width LS uses for a COLS value. No CP/M calls (host-tested).
 *
 * @param cols (I) The property COLS, 0 when not set.
 * @return LS_COLS_MIN..LS_COLS_MAX.
 */
uint8_t ls_width(uint16_t cols);

/*
 * The rows LS pages by, for a ROWS value. No CP/M calls (host-tested).
 *
 * @param rows (I) The property ROWS, SYSPROP_NONE when not set.
 * @return 0 for no pager, else LS_ROWS_MIN..255.
 */
uint8_t ls_rows(uint16_t rows);

/*
 * Parses the command tail: [D[U]:][pattern]. No CP/M calls (host-tested).
 *
 * The CCP gives a program the drive of a "B3:" in its FCB but not the user,
 * so the tail is read here rather than the FCB at $5C.
 *
 * @param tail (I) The tail, NUL terminated (leading blanks allowed).
 * @param drive (O) 0-3, or LS_SAME.
 * @param user (O) 0-15, or LS_SAME.
 * @param pattern (O) LS_PATTERN_LEN bytes: name and type, blank padded, '?' wild.
 * @return 1 when the tail is good, 0 when not.
 */
uint8_t ls_args(const char *tail, uint8_t *drive, uint8_t *user, char *pattern);

/*
 * Prints the files, paged when rows is not 0, then the sum line.
 *
 * @param v (I) Folded files, sorted.
 * @param n (I) Files in v.
 * @param drive (I) 0-3, for the sum line.
 * @param user (I) 0-15, for the sum line.
 * @param width (I) From ls_width().
 * @param rows (I) 0 for no pager, else LS_ROWS_MIN or more.
 */
void ls_print(const struct dir_entry *v, uint16_t n, uint8_t drive, uint8_t user, uint8_t width, uint8_t rows);

/*
 * Says that the workspace was full: "more than N entries, list is short".
 *
 * @param max (I) Entries the workspace held.
 */
void ls_overflow(uint16_t max);

/*
 * Says "LS: bad argument".
 */
void ls_bad(void);

#endif
