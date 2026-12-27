# I/O ports

Every I/O port the Z80M controller serves to the Z80. The Z80 has no other peripheral: console, disks, warm boot,
uptime and properties all go through `IN` and `OUT`. The code is the reference: `firmware/include/ioreq.h` (the port
table), `firmware/src/ioreq.cpp` (what each port does), `firmware/src/bus.cpp` (how a request is served).

## How a request is served

- Every `IN` and `OUT` of the Z80 pulls **/WAIT low** through a flip-flop. The Z80 waits until the controller has
  served the request; there is no timeout on the Z80 side.
- The controller reads **A0-A7 only**. The upper address byte is ignored, so `IN A,(n)` and `IN r,(C)` reach the same
  port whatever A or B hold.
- An `IN` puts `$FF` on the data bus first, then the answer. A request takes **about 18 microseconds**, a 128-byte
  sector about 4 ms.
- An `OUT` that blocks on the controller side (console or soft serial transmit) keeps the Z80 waiting until the byte
  is sent.
- An **unserved port reads `$FF`** and ignores writes. This also applies to an `IN` of a port that is only written
  (`$05`, `$06`) and to an `OUT` to a port that is only read (`$02`-`$04`, `$0E`, `$10`-`$13`).
- A Z80 `HALT` ends the session: the controller writes the disk buffer back, prints `Z80 halted, n requests in t ms`
  on the console and restarts the board through its watchdog.

## Status rule

**Success is `$00`.** Every status port follows this rule (`$03`, `$08`, `$0E`, `$1A`). An unserved port reads `$FF`,
so a program on a machine without the port never mistakes it for success.

## Port table

| Port | Dir | Data | Answer / effect | Used by |
|---|---|---|---|---|
| `$01` | IN | - | next received console byte, **`$00` if none** | BIOS, monitor |
| `$01` | OUT | byte | sent on the console (waits for the USART) | BIOS, monitor |
| `$02` | IN | - | `$FF` a console byte waits, `$00` none | BIOS |
| `$03` | IN | - | soft serial: `$00` in use, `$01` off in the setup | BIOS, XR/XS |
| `$04` | IN | - | soft serial: `$FF` a byte waits, `$00` none | BIOS, XR/XS |
| `$05` | OUT | block n | block n of CCP+BDOS into the scratchpad | BIOS (warm boot) |
| `$06` | OUT | any | write the disk buffer back to the medium; status at `$0E` | BIOS, monitor |
| `$08` | IN | - | read the selected sector into the scratchpad; **answer = status** | BIOS, monitor |
| `$08` | OUT | any | write the scratchpad to the selected sector; status at `$0E` | BIOS, monitor |
| `$09` | OUT / IN | disk 0-3 | select a disk, sets the status / reads the selected disk back | BIOS, monitor |
| `$0A` | OUT / IN | track high | latched, taken with `$0B` / high byte of the track in use | BIOS, monitor |
| `$0B` | OUT / IN | track low | sets the track (with the latched high byte) / low byte | BIOS, monitor |
| `$0C` | OUT / IN | sector high | latched, taken with `$0D` / high byte of the sector in use | BIOS, monitor |
| `$0D` | OUT / IN | sector low | sets the sector (with the latched high byte) / low byte | BIOS, monitor |
| `$0E` | IN | - | status of the last disk operation (see below) | BIOS, monitor |
| `$0F` | IN | - | soft serial: next received byte, `$00` if none or off | BIOS |
| `$0F` | OUT | byte | soft serial: sent (about 1 ms; nothing when off) | BIOS |
| `$10` | IN | - | **takes a new uptime reading**, gives bits 0-7 | XR/XS |
| `$11` | IN | - | bits 8-15 of the last reading | XR/XS |
| `$12` | IN | - | bits 16-23 of the last reading | - |
| `$13` | IN | - | bits 24-31 of the last reading | - |
| `$1A` | OUT | action | property action on the scratchpad (EXPAND, PATH entry) | CCP, LS, FM |
| `$1A` | IN | - | status of the last action: `$00` done, `$01` failed | CCP, LS, FM |
| `$80`-`$FF` | IN / OUT | byte | the **scratchpad**, 128 bytes | BIOS, CCP, monitor, LS, FM |

The monitor's `I PP` and `O PP VV` commands read and write any port by hand.

## Scratchpad `$80`-`$FF`

- **128 bytes** in the controller. Port `$80+i` is byte i. `IN` reads a byte, `OUT` writes one; nothing else happens.
- It carries one CP/M sector, one warm boot block, or one property line. **One buffer for all three**: it is
  overwritten by
  - `IN $08` (a successful read),
  - `OUT $05` (a block that exists),
  - `OUT $1A` (EXPAND when it succeeds; a PATH entry writes bytes 0 and 1 when it exists).
- A failed operation leaves the scratchpad unchanged. The uptime ports never touch it.
- It is all zeros when the controller starts the Z80.
- Read an answer **before the next disk access**. A program that calls the BDOS between writing and reading the
  scratchpad may find a sector there.

## Console `$01`, `$02`

The console is the controller's USART (9600 or 115200 baud, set in the setup).

- `IN $01` gives `$00` when nothing waits, so a received `$00` looks the same as no byte. **Check `$02` first** if
  `$00` matters (the BIOS does).
- The controller passes all 8 bits. The 7-bit option of the setup is applied in the **BIOS** (`CONIN`, `CONOUT`), not
  at the port; `READER` and `PUNCH` on `TTY:` stay 8 bit for XMODEM.
- The receive buffer holds 64 bytes. There is no flow control.

```
const:	in a,($02)			; $FF = a byte waits
	ret
conin:	in a,($02)
	or a
	jr z,conin			; wait for a byte
	in a,($01)			; take it
	ret
conout:	ld a,c
	out ($01),a
	ret
```

## Soft serial `$03`, `$04`, `$0F`

A second serial port, **9600 baud 8N1**, bit-banged on JP5 (`UR1:`/`UP1:` in the IOBYTE). It is switched on and off in
the setup.

- `IN $03`: `$00` = in use, `$01` = off (status rule).
- `$04` and `$0F` answer like the console's `$02` and `$01`. When the soft serial is off, `$04` reads `$00`, `$0F`
  reads `$00` and writes to `$0F` are dropped.
- `OUT $0F` takes about 1.04 ms; the Z80 waits that long.

The BIOS `READER` with `RDR:` = `UR1:`:

```
	in a,($03)			; off in the setup: nothing will come
	or a
	jr nz,eof			; give ^Z
wait:	in a,($04)
	or a
	jr z,wait
	in a,($0F)
	ret
```

## Disks `$06`, `$08`-`$0E`

Four disks A:-D: (0-3), each **1024 tracks x 32 sectors x 128 bytes = 4 MB**, as image files on the SD card or in the
NOR flash. No sector translation, no system tracks.

**Sequence:** select the disk (`OUT $09`), set the track (`OUT $0A` high byte, then `OUT $0B` low byte), set the sector
(`OUT $0C`, then `OUT $0D`), then

- **read:** `IN $08` reads the sector into the scratchpad and answers the status; copy 128 bytes from `$80`-`$FF`.
- **write:** fill `$80`-`$FF`, `OUT $08` (any value), then `IN $0E` for the status.

The high bytes are latched: write **both bytes every time**, high byte first. The low byte takes the value.
`IN $0A`-`$0D` read back the track and sector in use, not the latch.

**Status codes** (`IN $0E`, and the answer of `IN $08`):

| Code | Meaning |
|---|---|
| `$00` | done |
| `$01` | the medium failed (SD card or NOR flash) |
| `$02` | no such disk, or no image for it |
| `$03` | track (>= 1024) or sector (>= 32) out of range |

`OUT $09` sets the status as well: `$00` if the disk has an image, `$02` otherwise. The BIOS `SELDSK` uses this to
refuse a disk without an image. Setting the track or sector does not change the status.

**Write-back:** the controller keeps one 512-byte block of the medium in a buffer. A write changes the buffer only. The
buffer goes back to the medium when another block is needed, on `OUT $06`, after **1 s without disk access**, and when
the Z80 halts. The BIOS sends `OUT $06` at every warm boot and after every directory write, so the directory is on the
medium at once. A block whose write-back fails four times is dropped and reported as `$01`.

The BIOS read and write:

```
setpos:	ld a,(dsk)
	out ($09),a
	ld a,(trk+1)
	out ($0A),a			; high byte, latched
	ld a,(trk)
	out ($0B),a			; low byte, takes the track
	ld a,(sec+1)
	out ($0C),a
	ld a,(sec)
	out ($0D),a
	ret

read:	call setpos
	in a,($08)			; read into the scratchpad, A = status
	or a
	jr nz,error
	ld hl,(dma)
	ld bc,128*256+$80		; B = 128 bytes, C = port $80
rd:	in a,(c)
	ld (hl),a
	inc hl
	inc c
	djnz rd
	xor a
	ret

write:	call setpos
	ld hl,(dma)
	ld bc,128*256+$80
wr:	ld a,(hl)
	out (c),a
	inc hl
	inc c
	djnz wr
	out ($08),a			; write the scratchpad
	in a,($0E)			; status
	or a
	jr nz,error
	ret
```

## Warm boot `$05`

`OUT $05` with n copies block n of CCP+BDOS (128 bytes, from `$E300`) into the scratchpad. There are **46 blocks**
(0-45, `$E300`-`$F9FF`). A block number out of range leaves the scratchpad unchanged; there is no status. The
controller applies its setup patches to the blocks on the way (see [cpm-changes.md](cpm-changes.md)).

```
wboot:	ld sp,$0080
	out ($06),a			; disk buffer back
	ld hl,$E300
	ld d,0				; block number
blk:	ld a,d
	out ($05),a			; block d -> scratchpad
	ld bc,128*256+$80
cp:	in a,(c)
	ld (hl),a
	inc hl
	inc c
	djnz cp
	inc d
	ld a,d
	cp 46
	jr nz,blk
```

## Uptime `$10`-`$13`

Milliseconds since the controller started, **32 bit**, wraps after about 49 days.

- `IN $10` takes a new reading into a latch and gives bits 0-7. `$11`, `$12`, `$13` give bits 8-15, 16-23 and 24-31
  of **that same reading**, so the four bytes always belong together. Read `$10` first.
- The scratchpad is not touched.

XR and XS time their packets with the low 16 bits:

```
ms_now:	in a,($10)			; new reading, bits 0-7
	ld l,a
	in a,($11)			; bits 8-15 of the same reading
	ld h,a
	ret
```

## Properties `$1A`

Named values in the controller's EEPROM, set in the setup: **31 entries**, key **1-8 characters** `A-Z 0-9 _`, value
**1-24 characters** `$20`-`$7E` (case kept). Programs cannot write them.

`OUT $1A` runs an action on the scratchpad. `IN $1A` gives its status, **`$00` done, `$01` failed**, until the next
`OUT $1A`. Before any `OUT $1A` it reads `$01`.

| `OUT $1A` | Action |
|---|---|
| `$00` | **EXPAND** the line in the scratchpad |
| `$80+n` (n 0-127) | **PATH entry n**: scratchpad byte 0 = drive (0-3), byte 1 = user (0-15) |
| `$01`-`$7F` | no action, status `$01` |

### EXPAND

The scratchpad holds a **NUL-terminated line**. The controller replaces every `%NAME` in place:

- `%NAME` gives the value of property NAME. The name is the longest run of key characters after the `%`.
- An **unknown name stays as typed**, `%` included. So does a name of nine or more characters (it is not matched on
  its first eight) and a `%` without a name. `ERA %TMEP*.*` with a misspelt name never becomes `ERA *.*`.
- `%%` gives one `%`.
- **No second pass:** a `%` in a value stays.
- A result over **127 characters**, or a line without a NUL in its 128 bytes, is **refused**: status `$01`, the line
  unchanged.

The CCP expands every command line that contains a `%` (label `CMMND2`):

```
	ld hl,inbuff+2			; the line, NUL terminated
	ld bc,128*256+$80
out:	ld a,(hl)
	out (c),a			; 128 bytes into the scratchpad
	inc hl
	inc c
	djnz out
	xor a
	out ($1A),a			; EXPAND
	in a,($1A)
	or a
	jr nz,toolong			; refused (or no $1A: $FF) - run nothing
	ld hl,inbuff+2
	ld bc,128*256+$80
in:	in a,(c)			; the expanded line back
	ld (hl),a
	inc hl
	inc c
	djnz in
```

**LS and FM read single properties the same way** (`z80/lib/sysprop.c`): they write `%NAME` and a NUL, send EXPAND and
read the line back. If it comes back as `%NAME`, the property is not set. A value that is literally `%NAME` therefore
reads as not set. LS reads `COLS` and `ROWS`, FM reads `COLS`, `ROWS`, `FM_LEFT` and `FM_RIGHT`.

### PATH

`PATH` is a reserved key: entries `D[U]` separated by `,`, for example `A0,C15,B`.

- Drive letter **A-D** (the four disks), upper or lower case; user **0-15**, none means 0.
- Spaces around an entry are ignored.
- A malformed entry is **skipped**, and the next well-formed one takes its index. This includes E-P: CP/M could name
  those drives, but there is no disk behind them.
- `OUT $1A,$80+n` gives well-formed entry n. Status `$01` when there is no entry n (or no PATH); the scratchpad is
  then unchanged.

The CCP walks the entries with n = 0, 1, 2, ... until the status is `$01` (label `PATHSRCH`):

```
	ld c,$80			; entry 0
next:	ld a,c
	out ($1A),a
	in a,($1A)
	or a
	jp nz,notfound			; no entry n
	in a,($81)			; user
	ld e,a
	in a,($80)			; drive 0-3
	...				; try the program there
	inc c
	jr next
```

## Ports not served

Every port not listed here is not served: an `IN` reads `$FF`, an `OUT` is ignored. **There is no clock, no extra
memory and no DMA** on Z80M.
