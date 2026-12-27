/*
 * A directory as a list: scanned raw, sorted, folded into files.
 *
 * ONE SCAN, RAW, THEN SORT, THEN FOLD. Every directory entry the BDOS returns
 * becomes one dir_entry, extents included; the sort puts a file's extents
 * next to each other and the fold merges them in one pass. Folding while
 * scanning would need a search over everything seen so far for every entry --
 * at 1024 entries half a million compares of twelve bytes on a Z80.
 *
 * Shared by LS and FM; both scan one user (the drive in byte 0 of the
 * search FCB, the user selected with BDOS 32). A '?' in byte 0 would give
 * all sixteen user areas in one scan, byte 0 of each raw entry being its
 * user; no tool does that yet.
 *
 * >>> With '?' in byte 0 the BDOS does not select a drive (GETFST skips
 * >>> AUTOSEL): such a scan runs on the CURRENT drive, so the caller selects
 * >>> it first (BDOS 14).
 */
#ifndef DIR_H
#define DIR_H

#include <stdint.h>

/* Name and type, as they sit in a directory entry: 8 + 3, blank padded. */
#define DIR_NAME_LEN    11
#define DIR_BASE_LEN    8           /* the name before the type */

/* Attribute bits, out of the high bits of the three type characters. */
#define DIR_ATTR_RO     0x01
#define DIR_ATTR_SYS    0x02
#define DIR_ATTR_ARC    0x04

/* User numbers 0-15; byte 0 of an entry above that is a free slot ($E5). */
#define DIR_USER_MAX    15

/* The drives Z80M has (firmware DISK_COUNT): A-D. */
#define DIR_DRIVES      4

/* dir_du: no user typed, the caller's stands. */
#define DIR_SAME        0xFF

/* The width of an entry line: dir_line() takes 30-50. */
#define DIR_LINE_MIN    30
#define DIR_LINE_MAX    50

/* 16 bytes, so an index is a shift. */
struct dir_entry {
    uint8_t user;                   /* 0-15, byte 0 of the directory entry */
    char name[DIR_NAME_LEN];        /* attribute bits masked */
    uint8_t attr;                   /* DIR_ATTR_* */
    uint8_t pad;
    uint16_t records;               /* of this entry; after the fold, of the file */
};

/*
 * Runs one directory search (BDOS 17/18) and keeps every entry it returns.
 * The DMA address is $0080 again afterwards.
 *
 * @param fcb (I) Search FCB: drive 1-16, pattern, EX and S2 '?'; byte 0 '?'
 *            for all users of the current drive.
 * @param v (O) Up to max entries.
 * @param max (I) Room in v.
 * @param overflow (O) 1 when the directory held more than max entries.
 * @return Entries in v.
 */
uint16_t dir_scan(const void *fcb, struct dir_entry *v, uint16_t max, uint8_t *overflow);

/*
 * Orders two entries: user first, then the eleven name bytes (plain ASCII).
 *
 * @param a (I) Entry.
 * @param b (I) Entry.
 * @return -1, 0 or 1.
 */
int8_t dir_cmp(const struct dir_entry *a, const struct dir_entry *b);

/*
 * Sorts by dir_cmp, in place (Shell sort). No CP/M calls.
 *
 * @param v (I/O) Entries.
 * @param n (I) Entries in v.
 */
void dir_sort(struct dir_entry *v, uint16_t n);

/*
 * Merges sorted neighbours of the same user and name into one file: records
 * summed, attributes or-ed. No CP/M calls.
 *
 * @param v (I/O) Sorted entries; files afterwards.
 * @param n (I) Entries in v.
 * @return Files in v.
 */
uint16_t dir_fold(struct dir_entry *v, uint16_t n);

/*
 * Kilobytes of a file, rounded up. No CP/M calls.
 *
 * @param records (I) 128-byte records.
 * @return KB.
 */
uint16_t dir_kb(uint16_t records);

/*
 * Lays out one entry: "NAME    .TYP nnnnK R/O SYS ARC", the size and the
 * attribute slots right-aligned to the width. No CP/M calls.
 *
 * @param e (I) A folded file.
 * @param width (I) DIR_LINE_MIN..DIR_LINE_MAX.
 * @param line (O) width + 1 bytes; the line, trailing blanks cut, and a NUL.
 * @return Characters in line.
 */
uint8_t dir_line(const struct dir_entry *e, uint8_t width, char *line);

/*
 * Parses a drive and user: a letter A-D, 0-2 digits (0-15), then ':' or
 * the end of the string. No CP/M calls.
 *
 * @param s (I) The text.
 * @param drive (O) 0-3, set when good.
 * @param user (O) 0-15, or DIR_SAME without digits; set when good.
 * @return Characters used (with the ':'), 0 when bad.
 */
uint8_t dir_du(const char *s, uint8_t *drive, uint8_t *user);

/*
 * Parses an 8.3 name or pattern as the CCP does ('*' fills with '?', upper
 * case). Stops at the first character that cannot stand in a name. No CP/M
 * calls.
 *
 * @param s (I/O) The text; advanced past the name.
 * @param name (O) DIR_NAME_LEN bytes, blank padded.
 * @return 1 when good, 0 for a part too long or characters after a '*'.
 */
uint8_t dir_pattern(const char **s, char *name);

/*
 * Matches a name against a pattern ('?' matches any character). No CP/M
 * calls.
 *
 * @param pattern (I) DIR_NAME_LEN bytes.
 * @param name (I) DIR_NAME_LEN bytes.
 * @return 1 when it matches.
 */
uint8_t dir_match(const char *pattern, const char *name);

/*
 * Upper-cases a letter. No CP/M calls.
 *
 * @param c (I) Character.
 * @return c, upper case when it was a lower case letter.
 */
char dir_upper(char c);

/*
 * Writes a number in decimal. No CP/M calls.
 *
 * @param buf (O) 6 bytes: the digits and a NUL.
 * @param v (I) Number.
 * @return Digits written.
 */
uint8_t dir_num(char *buf, uint16_t v);

/*
 * Writes a DU: as the prompt does: "B3:", "B:" for user 0. No CP/M calls.
 *
 * @param buf (O) 5 bytes: the text and a NUL.
 * @param drive (I) 0-15.
 * @param user (I) 0-15.
 * @return Characters written.
 */
uint8_t dir_du_text(char *buf, uint8_t drive, uint8_t user);

#endif
