/*
 * The console, through BDOS 6 only.
 *
 * >>> NOT BDOS 2: DRI's BDOS 2 keeps any key but ^S in a
 * >>> one-character buffer and then stops looking at the console, and BDOS
 * >>> 6's key read never sees that buffer. A program that writes with BDOS 6
 * >>> and reads its keys with BDOS 6 owns the console.
 *
 * The ANSI sequences are for FM; LS uses only the plain part. Rows and
 * columns are counted from 1, as the terminal counts them.
 */
#ifndef TERM_H
#define TERM_H

#include <stdint.h>

/* Console characters. */
#define TERM_CTRL_C     0x03
#define TERM_BS         0x08
#define TERM_LF         0x0A
#define TERM_CR         0x0D
#define TERM_CTRL_S     0x13
#define TERM_ESC        0x1B
#define TERM_DEL        0x7F

/*
 * Writes a character.
 *
 * @param c (I) Character (not $FF or $FE, BDOS 6 reads those as requests).
 */
void term_putc(char c);

/*
 * Writes a string.
 *
 * @param s (I) NUL terminated.
 */
void term_puts(const char *s);

/*
 * Writes a number in decimal.
 *
 * @param v (I) Number.
 */
void term_num(uint16_t v);

/*
 * Writes CR LF.
 */
void term_crlf(void);

/*
 * Reads a key if there is one.
 *
 * @return The key, 0 when none.
 */
uint8_t term_key(void);

/*
 * Waits for a key.
 *
 * @return The key.
 */
uint8_t term_wait(void);

/*
 * Moves the cursor (ESC [r;cH).
 *
 * @param row (I) 1-based.
 * @param col (I) 1-based.
 */
void term_at(uint8_t row, uint8_t col);

/*
 * Inverse on (ESC [7m) or all attributes off (ESC [0m).
 *
 * @param on (I) Non-zero for inverse.
 */
void term_inverse(uint8_t on);

/*
 * Clears the screen (ESC [2J) and homes the cursor.
 */
void term_cls(void);

/*
 * Clears from the cursor to the end of the line (ESC [K).
 */
void term_eol(void);

#endif
