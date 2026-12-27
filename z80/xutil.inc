; *****************************************************************************
; *** XR/XS - Common Utilities                                              ***
; ***                                                                       ***
; *** Part of XR/XS: Copyright 2017 Mats Engstrom, SmallRoomLabs, MIT       ***
; *** licence; modified for Z80M (THIRD_PARTY_NOTICES.md).                  ***
; ***                                                                       ***
; *** Included behind the main program of xr.z80 and xs.z80; each program   ***
; *** defines var_old_sp, var_t0, var_soft and stack_top behind its image.  ***
; *****************************************************************************

; ### Start: BIOS page into the jumps, own stack, channel and name checked
; <f: Z = ok; NZ: hl = the message to exit with
; The stack switch happens here, so this must be the first call and the
; return address is moved over to the new stack.
x_start:
	pop de									; return address
	ld (var_old_sp),sp
	ld sp,stack_top
	push de
	ld a,(pz_wboot_hi)
	ld (bios_const+jp_page),a
	ld (bios_conout+jp_page),a
	ld (bios_punch+jp_page),a
	ld (bios_reader+jp_page),a
	ld a,(pz_iobyte)						; the console or the soft serial pair
	and iobyte_chan
	ld (var_soft),a							; 0 = console, else the soft serial
	jr z,x_start_args
	cp iobyte_soft
	ld hl,msg_channel
	ret nz
	in a,(io_ser_on)
	or a
	ld hl,msg_ser_off
	ret nz
x_start_args:
	ld hl,msg_usage
	ld a,(dfcb_name)						; a name, no wildcard
	cp ' '
	jr z,x_start_bad
	ld de,dfcb_name
	ld b,name_len
x_start_name:
	ld a,(de)
	cp chr_wild
	jr z,x_start_bad
	inc de
	djnz x_start_name
	xor a
	ret
x_start_bad:
	or $FF									; NZ (A is never 0 here)
	ret

; ### Exit with a message, back to the CCP
; >hl: Message
x_exit:
	call print
	ld sp,(var_old_sp)
	ret

; ### Receive with Timeout (seconds by the controller's uptime)
; >b: Seconds
; <a: The byte (carry clear) - carry set: timeout
; <b: Seconds left (when a byte came)
; Changes de, hl.
rx_timed:
	push bc
	call ms_now
	ld (var_t0),hl
rx_poll:
	call rx_status
	or a
	jr nz,rx_got
	call ms_now								; elapsed = now - t0 (16 bit, wraps)
	ld de,(var_t0)
	or a
	sbc hl,de
	ld de,ms_per_sec
	or a
	sbc hl,de
	jr c,rx_poll
	pop bc
	djnz rx_timed
	scf
	ret
rx_got:
	call bios_reader
	pop bc
	or a									; carry clear, A kept
	ret

; ### Receive Status of the Channel (console or soft serial)
; <a: Non-zero if a byte waits
rx_status:
	ld a,(var_soft)
	or a
	jp z,bios_const
	in a,(io_ser_stat)
	ret

; ### Progress Dot: on the console, only while the soft serial carries the data
dot:
	ld a,(var_soft)
	or a
	ret z
	ld c,'.'
	jp bios_conout

; ### Uptime, low 16 bits
; <hl: Milliseconds
ms_now:
	in a,(io_uptime0)
	ld l,a
	in a,(io_uptime1)
	ld h,a
	ret

; ### Purge: drops input until the line is quiet for t_char
purge:
	ld b,t_char
	call rx_timed
	jr nc,purge
	ret

; ### Second CAN: a CAN counts only when another follows within t_char
; <f: Z = cancelled
can_second:
	ld b,t_char
	call rx_timed
	jr c,can_no
	cp x_can
	ret
can_no:
	or $FF									; NZ
	ret

; ### Send CAN CAN
can_send:
	ld c,x_can
	call bios_punch
	ld c,x_can
	jp bios_punch

; ### Print a String
; >hl: The string, 0-terminated
print:
	ld a,(hl)
	or a
	ret z
	push hl
	ld c,a
	call bios_conout
	pop hl
	inc hl
	jr print

; ### Print the File Name of the Default FCB (8.3 without spaces)
print_name:
	ld hl,dfcb_name
	ld b,name_len
pn_loop:
	ld a,b
	cp name_type
	jr nz,pn_char
	ld a,'.'
	call pn_out
pn_char:
	ld a,(hl)
	and chr_attr
	cp ' '
	call nz,pn_out
	inc hl
	djnz pn_loop
	ret
pn_out:
	push bc
	push hl
	ld c,a
	call bios_conout
	pop hl
	pop bc
	ret

; ### BIOS jumps (page patched by x_start)
bios_const:
	jp bios_const_lo
bios_conout:
	jp bios_conout_lo
bios_punch:
	jp bios_punch_lo
bios_reader:
	jp bios_reader_lo

; === Common Data =============================================================
msg_channel:
	defb "RDR:/PUN: not available - set both to TTY: or to UR1:/UP1: with STAT",chr_cr,chr_lf,0
msg_ser_off:
	defb "Soft serial is off (setup)",chr_cr,chr_lf,0
msg_crlf:
	defb chr_cr,chr_lf,0
msg_errors:
	defb chr_cr,chr_lf,"Too many errors",chr_cr,chr_lf,0
msg_cancel:
	defb chr_cr,chr_lf,"Cancelled",chr_cr,chr_lf,0
