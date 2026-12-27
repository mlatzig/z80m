/*
 * FM -- two panels over the drives, in the shape of Norton Commander.
 *
 * Each panel shows one DU:, its list read by dir_scan (z80/lib) into the
 * workspace above the program; what is left of the workspace is the copy
 * buffer. The screen is ANSI (term.c): row 1 the panels' heads, the last row
 * the status line, the rows between the files.
 *
 * THE TERMINAL'S SIZE COMES FROM COLS AND ROWS, as for LS, and FM keeps its
 * own limits: two panels of a whole entry need 64 columns, and a panel wider
 * than an entry of DIR_LINE_MAX is left blank on the right, as LS caps its
 * line.
 *
 * The files without CP/M calls (panel.c, key.c) are host-tested; the rest
 * (draw.c, prompt.c, ops.c, main.c) is checked on the board.
 */
#ifndef FM_H
#define FM_H

#include <stdint.h>

#include "dir.h"

/* The width FM uses, out of COLS; unset is FM_COLS_NONE. */
#define FM_COLS_MIN     64
#define FM_COLS_MAX     132
#define FM_COLS_NONE    80

/* The height FM uses, out of ROWS; unset is FM_ROWS_NONE. */
#define FM_ROWS_MIN     8
#define FM_ROWS_MAX     60
#define FM_ROWS_NONE    24

/* Rows not holding files: the heads and the status line. */
#define FM_ROWS_KEPT    2

/* Entries a panel holds at most: a whole directory. */
#define FM_PANEL_MAX    1024

/* Characters of an input: "B15:" or "ABCDEFGH.TYP". */
#define FM_INPUT_MAX    12

/* A marked file: a bit in dir_entry.pad, so no second array. */
#define FM_MARK         0x01

/* The two panels. */
#define FM_LEFT         0
#define FM_RIGHT        1
#define FM_PANELS       2

/* Where the screen is cut. */
struct fm_geom {
    uint8_t width;                  /* FM_COLS_MIN..FM_COLS_MAX */
    uint8_t height;                 /* FM_ROWS_MIN..FM_ROWS_MAX */
    uint8_t panel;                  /* (width - 1) / 2; a '|' between the two */
    uint8_t entry;                  /* the entry line: min(panel - 1, DIR_LINE_MAX) */
    uint8_t list;                   /* rows of files: height - FM_ROWS_KEPT */
};

/* One panel: its DU:, its list, where the cursor stands. */
struct fm_panel {
    struct dir_entry *v;            /* the folded, sorted files */
    uint16_t n;                     /* files in v */
    uint16_t max;                   /* room in v */
    uint16_t top;                   /* first file shown */
    uint16_t cur;                   /* the cursor's file */
    uint8_t drive;                  /* 0-3 */
    uint8_t user;                   /* 0-15 */
    uint8_t over;                   /* 1 when the directory held more than max */
};

/* What a key means. */
#define FM_K_NONE       0
#define FM_K_UP         1
#define FM_K_DOWN       2
#define FM_K_PGUP       3
#define FM_K_PGDN       4
#define FM_K_TAB        5
#define FM_K_MARK       6
#define FM_K_COPY       7
#define FM_K_DEL        8
#define FM_K_REN        9
#define FM_K_ATTR       10
#define FM_K_FIND       11
#define FM_K_DU         12
#define FM_K_READ       13
#define FM_K_QUIT       14
#define FM_K_ESC        15

/* A key source: one byte, 0 when none (poll) or always one (wait). */
typedef uint8_t (*fm_get_t)(void);

/* --- panel.c: no CP/M calls --------------------------------------------- */

/*
 * Cuts the screen.
 *
 * @param cols (I) The property COLS, 0 when not set.
 * @param rows (I) The property ROWS, 0 when not set.
 * @param g (O) The geometry.
 */
void fm_geom(uint16_t cols, uint16_t rows, struct fm_geom *g);

/*
 * Moves the cursor and keeps it in view.
 *
 * @param p (I/O) Panel.
 * @param delta (I) Files to move, negative is up; 0 only fits the view.
 * @param list (I) Rows of files on the screen.
 */
void fm_move(struct fm_panel *p, int16_t delta, uint8_t list);

/*
 * Marks or unmarks the file under the cursor.
 *
 * @param p (I/O) Panel.
 */
void fm_toggle(struct fm_panel *p);

/*
 * Marks exactly the files matching a pattern.
 *
 * @param p (I/O) Panel.
 * @param pattern (I) DIR_NAME_LEN bytes, or 0 to clear all marks.
 */
void fm_mark_all(struct fm_panel *p, const char *pattern);

/*
 * Counts the marked files.
 *
 * @param p (I) Panel.
 * @return Marked files.
 */
uint16_t fm_marks(const struct fm_panel *p);

/*
 * Finds a file by name.
 *
 * @param p (I) Panel.
 * @param name (I) DIR_NAME_LEN bytes.
 * @return Its index, or p->n when it is not there.
 */
uint16_t fm_find(const struct fm_panel *p, const char *name);

/*
 * Puts the cursor back after a new list: on the same name if it is still
 * there, else on the same row.
 *
 * @param p (I/O) Panel with its new list.
 * @param name (I) DIR_NAME_LEN bytes: the file the cursor was on.
 * @param cur (I) The index it was at.
 * @param list (I) Rows of files on the screen.
 */
void fm_reselect(struct fm_panel *p, const char *name, uint16_t cur, uint8_t list);

/* --- key.c: no CP/M calls ----------------------------------------------- */

/*
 * Reads one key and says what it means.
 *
 * @param wait (I) Returns the next byte, waiting for it.
 * @param poll (I) Returns the next byte or 0; used after ESC.
 * @return FM_K_*.
 */
uint8_t fm_key(fm_get_t wait, fm_get_t poll);

/* --- draw.c ------------------------------------------------------------ */

/*
 * Draws the whole screen.
 */
void fm_draw_all(void);

/*
 * Draws a panel's head and files.
 *
 * @param side (I) FM_LEFT or FM_RIGHT.
 */
void fm_draw_panel(uint8_t side);

/*
 * Draws one row of files of a panel.
 *
 * @param side (I) FM_LEFT or FM_RIGHT.
 * @param index (I) The file's index (a row past the list is blank).
 */
void fm_draw_row(uint8_t side, uint16_t index);

/*
 * Writes the status line.
 *
 * @param s (I) Text, NUL terminated; 0 for an empty line.
 */
void fm_status(const char *s);

/* --- prompt.c ---------------------------------------------------------- */

/*
 * Asks for a line in the status line.
 *
 * @param label (I) Text before the input.
 * @param buf (O) FM_INPUT_MAX + 1 bytes.
 * @return 1 when ended with CR, 0 when cancelled with ESC.
 */
uint8_t fm_input(const char *label, char *buf);

/*
 * Asks a question answered by one key.
 *
 * @param label (I) The question.
 * @param keys (I) The upper case keys that answer it, e.g. "YN".
 * @return The key (upper case), 0 for ESC.
 */
uint8_t fm_ask(const char *label, const char *keys);

/* --- ops.c ------------------------------------------------------------- */

/*
 * Reads a panel's list.
 *
 * @param p (I/O) Panel: drive, user, v, max set; n, over set here.
 */
void fm_read(struct fm_panel *p);

/*
 * Copies the marked files (or the one under the cursor) to the other panel.
 *
 * @param from (I) Source panel.
 * @param to (I) Destination panel.
 * @return Files copied.
 */
uint16_t fm_op_copy(struct fm_panel *from, struct fm_panel *to);

/*
 * Deletes the marked files (or the one under the cursor), after a question.
 *
 * @param p (I) Panel.
 */
void fm_op_delete(struct fm_panel *p);

/*
 * Renames the file under the cursor.
 *
 * @param p (I) Panel.
 */
void fm_op_rename(struct fm_panel *p);

/*
 * Toggles R/O or SYS of the marked files (or the one under the cursor).
 *
 * @param p (I) Panel.
 */
void fm_op_attr(struct fm_panel *p);

/* --- main.c ------------------------------------------------------------ */

extern struct fm_geom fm_g;
extern struct fm_panel fm_p[FM_PANELS];
extern uint8_t fm_active;           /* FM_LEFT or FM_RIGHT */
extern uint8_t *fm_buf;             /* the copy buffer */
extern uint16_t fm_buf_records;     /* its size in 128-byte records */
extern uint8_t fm_caller;           /* the user FM was started in */

#endif
