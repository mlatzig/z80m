/*
 * CP/M 2.2 numbers the tools share: BDOS functions, FCB and directory
 * entry offsets, fixed addresses. One place, so a number cannot differ
 * between LS, FM and the library.
 */
#ifndef CPMDEF_H
#define CPMDEF_H

/* BDOS functions (CALL 5 with C). */
#define CPM_BDOS_DCIO       6       /* direct console: E=$FF read, else write E */
#define CPM_BDOS_SETDSK     14
#define CPM_BDOS_OPEN       15
#define CPM_BDOS_CLOSE      16
#define CPM_BDOS_SEARCH     17
#define CPM_BDOS_NEXT       18
#define CPM_BDOS_DELETE     19
#define CPM_BDOS_READ       20
#define CPM_BDOS_WRITE      21
#define CPM_BDOS_MAKE       22
#define CPM_BDOS_RENAME     23
#define CPM_BDOS_GETDSK     25
#define CPM_BDOS_SETDMA     26
#define CPM_BDOS_ATTR       30
#define CPM_BDOS_GETDPB     31
#define CPM_BDOS_USER       32      /* E=$FF get, else set E */

#define CPM_USER_GET        0xFF
#define CPM_DCIO_INPUT      0xFF
#define CPM_FAIL            0xFF    /* open, search, delete, make, rename, attributes */

/* Addresses. */
#define CPM_TAIL            0x0080  /* the CCP's command tail: length, then text */
#define CPM_DMA_DEFAULT     0x0080
#define CPM_TAIL_MAX        127

/* A record, an FCB, a directory entry. */
#define CPM_RECORD          128
#define CPM_FCB_LEN         36
#define CPM_ENTRY_BYTES     32
#define CPM_FCB_TYPE        9       /* the type bytes carry R/O, SYS, ARC in bit 7 */
#define CPM_FCB_EX          12
#define CPM_FCB_S2          14
#define CPM_FCB_RC          15
#define CPM_FCB_NEW         16      /* BDOS 23: the new name from here */
#define CPM_ATTR_BIT        0x80
#define CPM_WILD            '?'

/* The DPB. */
#define CPM_DPB_EXM         4

#endif
