; *****************************************************************************
; *** XR/XS - Common Definitions                                            ***
; ***                                                                       ***
; *** Part of XR/XS: Copyright 2017 Mats Engstrom, SmallRoomLabs, MIT       ***
; *** licence; modified for Z80M (THIRD_PARTY_NOTICES.md).                  ***
; ***                                                                       ***
; *** Included at the top of xr.z80 and xs.z80.                             ***
; *****************************************************************************

; ### CP/M
pz_wboot_hi:	equ $0002					; page of the BIOS (warm boot vector)
pz_iobyte:		equ $0003					; IOBYTE
bdos:			equ $0005					; BDOS entry
dfcb:			equ $005C					; default FCB (file name from the CCP)
dfcb_name:		equ dfcb+1					; 8 + 3 name bytes
dfcb_ex:		equ dfcb+12					; extent
dfcb_cr:		equ dfcb+32					; current record
name_len:		equ 11						; 8.3 without the dot
name_type:		equ 3						; name bytes left when the type starts
chr_wild:		equ '?'						; the CCP expands * to ?
chr_attr:		equ $7F						; name byte without attribute bit
chr_cr:			equ 13						; carriage return
chr_lf:			equ 10						; line feed
iobyte_chan:	equ $3C						; RDR: and PUN: fields (iobyte_rdr | iobyte_pun
											; of bios.z80), 0 = both TTY:
iobyte_soft:	equ $28						; both fields 2: RDR: = UR1:, PUN: = UP1: (JP5)

; ### BIOS entries (low byte; the page is patched in at the start)
bios_const_lo:	equ $06						; console status
bios_conout_lo:	equ $0C						; console out
bios_punch_lo:	equ $12						; PUN: out
bios_reader_lo:	equ $15						; RDR: in
jp_page:		equ 2						; offset of the page byte in JP nn

; ### IO Addresses (Z80M port table, see firmware/include/ioreq.h)
io_ser_on:		equ $03						; IN: soft serial $00 on, else off (setup)
io_ser_stat:	equ $04						; IN: soft serial $FF = byte waiting
io_uptime0:		equ $10						; IN: takes an uptime reading (ms), bits 0-7
io_uptime1:		equ $11						; IN: bits 8-15 of that reading

; ### XMODEM
x_soh:			equ $01						; start of a 128-byte packet
x_stx:			equ $02						; start of a 1 KB packet (XMODEM-1K, refused)
x_eot:			equ $04						; end of the file
x_ack:			equ $06						; packet good
x_nak:			equ $15						; packet bad / send please
x_can:			equ $18						; cancel (counts only twice in a row)
pkt_data:		equ 128						; data bytes per packet
pkt_tries:		equ 10						; NAKs or sends per packet before giving up

; ### Timing
ms_per_sec:		equ 1000					; uptime units per second
t_char:			equ 1						; s: one byte inside a packet, purge, 2nd CAN
stack_size:		equ 64						; own stack
