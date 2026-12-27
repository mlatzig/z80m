# Changes to CP/M 2.2

Every change Z80M made to Digital Research's CP/M 2.2 CCP and BDOS. The source is `z80/cpm22.z80`: the
reconstruction by Clark A. Calkins (1981) of DRI's CCP and BDOS, converted from TASM to z88dk-z80asm syntax. Each
change is marked `Z80M` in the source; the header block at the top lists them. Converted pseudo-ops (`.equ`, `.db`,
`.dw` to `equ`, `defb`, `defw`) are not changes and are not listed here.

The BIOS (`z80/bios.z80`) is Z80M's own work and not part of this list. The licence of the CP/M source is in
[LICENSE-CPM.txt](../LICENSE-CPM.txt).

## Memory layout

| | DRI, 64 KB | Z80M |
|---|---|---|
| CCP (`CBASE`) | `$E400` | **`$E300`** |
| `PATTRN2` | `$EC00` | `$EC00` |
| BDOS entry (`FBASE`) | `$EC06` | `$EC06` |
| BIOS | `$FA00` | `$FA00` |
| CCP size | 2048 bytes | 2304 bytes |
| largest `.COM` | 57 984 bytes (453 records) | **57 728 bytes (451 records)** |

- **The CCP starts one page lower**, at `$E300`, to make room for the extensions below. The BDOS and the BIOS stay
  where they are, so programs that read the BDOS address from `$0006` see the usual value.
- Only the `Bad load` limit drops by 256 bytes. The CCP loads a `.COM` up to `CBASE`; with DRI's check the last record
  must end below it, so the largest file is `CBASE - $0100 - 128` bytes.
- The Calkins source assembles for a 62 KB system (`MEM equ 62`, `org (MEM-7)*1024`). Z80M sets the origin directly
  (`CCPBASE equ $E300`) and drops `MEM`.
- The fake BIOS jump table at the end of the source (17 `JP 0`) became `EQU`s to `$FA00+3n`. The real table is in
  `bios.z80`.
- CCP+BDOS are `$E300`-`$F9FF`, **exactly 5888 bytes**. The build checks the size.

### Padding

- **Before `PATTRN2`** ("Room for expansion", DRI 13 bytes): the padding is computed
  (`defs $EC00-CCPBASE-ASMPC`), so `PATTRN2` stays at `$EC00` and the BDOS entry at `$EC06` whatever size the CCP has.
  Assembly fails if the CCP grows too big.
- **0 bytes are left in the CCP.** `NBYTES`, its last variable, ends at `$EC00`. A further change to the CCP means
  moving it another page down (the TPA 256 bytes smaller).
- **Before the BIOS** ("Extra space ?", DRI 4 bytes): also computed (`defs $FA00-CCPBASE-ASMPC`), so the BDOS keeps
  its size when code in it shrinks. It is 15 bytes now (the DEL change saved 11).

## Prompt

**The prompt shows the drive in upper case and the user number when it is not 0:** `A>`, `A5>`, `B12>`.

- Where: `CMMND1`, `CMMND1T`, `CMMND1U`.
- Why: a `DU:` prefix can change the user area for good (see below), so the prompt has to say where you are. The
  Calkins source prints the drive in lower case (`ADD A,'a'`); Z80M uses `'A'`.

## DU: prefix

**A drive letter may carry a user number: `B3:`.** It works on commands and on file names.

| Input | Effect |
|---|---|
| `B3:STAT` | loads `STAT.COM` from B: user 3. The program **runs in your drive and user area**. |
| `DIR B3:`, `TYPE A2:READ.ME`, `ERA C7:*.BAK` | the built-in command works on that drive and user area |
| `B3:` alone | moves to B: user 3 **for good** (the prompt becomes `B3>`) |
| `A15:` | the highest user area (users 0-15) |
| `A16:`, `A20:`, `A256:` | syntax error, for example `A16:?` |
| `H20.TMP`, `A100.COM` | file names, not prefixes (no colon behind the digits) |
| `12:30` | not a drive (digits count only behind a letter A-P), as in DRI |

Rules:

- The prefix's user area holds **until the command ends**. The CCP gives the caller's area back when it returns to
  the prompt (`CMMND1`), on a syntax error (`SYNERR`), together with the drive (`RESETDR`) and before a program starts
  (`UNKWN8`). A user number on a program's argument is therefore not passed to the program; the drive is, in the FCB
  as in DRI.
- Only the first prefix on a line saves the caller's area; a second one does not overwrite it.
- While a prefix is armed, `SETCDRV` puts the **caller's** area into `$0004`, so a warm boot during the command (`^C`
  at ERA's question) does not keep the prefix's area.
- A bare `B3:` disarms the save (`UNKNOWN` sets `CUSER` to `$FF`), so the area is not given back.
- Where: `CONVERT` (`CONVRTU` to `CONVRTZ`, `CONVRTO`, `CONVRTV`), `RESETUSR`, `RESETDR`, `SETCDRV`, `SYNERR`,
  `UNKNOWN`, `UNKWN8`; the variable `CUSER` (caller's area, `$FF` = no prefix).
- **File names that start with a letter and digits** (`H20.TMP`) were rejected by an earlier version of the parser.
  Now too many digits for a user area are an error only when a colon follows them (`CONVRTO`); otherwise the text is a
  file name, as in DRI.

## DIR

**DIR prints a set number of names per line, with `|` between them and no `A:` at the start of a line.**

```
A>DIR
PIP     COM|STAT    COM|SUBMIT  COM|XR      COM
XS      COM|LS      COM|FM      COM
```

- One name is 12 columns plus the separator: n names take `13*n - 1` columns. The setup offers 3, 4 (the default,
  DRI's count), 5 or 6 names: 38, 51, 64 or 77 columns.
- DRI prints `A: NAME     TYP : NAME     TYP` with four names fixed by `AND 03H`.
- Where: `DIRECT2` to `DIRECT5`. The operands of `DIRWID1` (`CP n`, names per line) and `DIRWID2` (`CP n-1`, the last
  name of a line) are **patched by the controller** from the setup; `CP 4` and `CP 3` as assembled.

## No VERIFY halt

**The CCP no longer halts the machine when the serial number bytes differ.**

- DRI's `UNKNOWN` called `VERIFY`, which compared `PATTRN1` with `PATTRN2` (the six bytes in front of the BDOS entry)
  and jumped to `HALT` (`DI`, `HLT`) on a difference.
- Why: a program that puts its stack at the BDOS entry (Hi-Tech C) overwrites `PATTRN2`. When it returned by `RET`,
  the next command that is not built in halted the machine.
- Where: the `CALL VERIFY` in `UNKNOWN` and the routine `VERIFY` are removed (23 bytes). `HALT`, `PATTRN1` and
  `PATTRN2` are still in the source; `PATTRN2` keeps the BDOS entry at `$EC06`.

## DEL erases like BS

**In BDOS function 10 (read console buffer), DEL (`$7F`) erases the last character like BS.** DRI echoes the deleted
character instead (the Teletype "rubout").

- Why: terminal programs send DEL for the Backspace key by default.
- Where: `RDBUFF`. `CP BS` and `CP DEL` both go to `RDBUFDEL`, DRI's backspace code; the DRI rubout code (`RDBUF3`) is
  removed (11 bytes).

## SUBMIT on A:

**No change to the CCP.** DRI's CCP reads `$$$.SUB` from drive A: (`GETINP`, "Always use drive A for submit"), but
DRI's `SUBMIT.COM` writes it to the current drive, so SUBMIT started from another drive does nothing. Z80M keeps the
CCP and patches `SUBMIT.COM` instead: the FCB drive byte at **file offset `$04BB`, `00` to `01`**, makes it write to
A:.

## % expansion

**A command line is expanded before it runs: `%NAME` becomes the value of the property NAME.** Properties are set in
the controller's setup.

- Every line passes `CMMND2`: typed, from `$$$.SUB` and the cold start command. The `Y` answer of `ERA *.*` does not
  (it is read in `ERASE`).
- A line without `%` never reaches the controller.
- A line with `%` goes to the controller's scratchpad (128 bytes from `INBUFF+2`), port `$1A` action EXPAND expands it
  in place, and the line comes back.
- When the controller refuses (a result over 127 characters), the CCP prints **`Too long`** and runs nothing: a line
  cut short could still be a legal command. A controller without port `$1A` answers `$FF` and gets the same result.
- An unknown name stays as typed; `%%` gives `%`. The rules are in [ioreq.md](ioreq.md#expand).
- Where: `CMMND2`, `CMMNDP`, `CMMNDO`, `CMMNDI`, `CMMNDL`, `TOOLONG`, `CMMNDX` (DRI's `CMMND2`).

## PATH search

**A program that is not found where you stand is searched along the property `PATH`.**

- Only without a typed prefix: `B:CMD` or `B3:CMD` searches nowhere else (exclusive, as with DOS).
- The CCP asks the controller for PATH entry 0, 1, 2, ... (port `$1A`, action `$80+n`) and tries each drive and user
  area in turn. The entry for the current drive and user is skipped (tried already).
- A candidate is armed like a typed `DU:` prefix (`CHGDRV`, `CUSER`), so loading and `RESETDR` behave as for one: the
  program runs in your drive and user area.
- No entry left: `CMD?` as in DRI.
- Where: `UNKWN2` jumps to `PATHSRCH` (DRI: `UNKWN9`) when the open fails; `PATHS1` to `PATHS3`; the load starts at
  the new label `UNKWNL`.

## CCP stack: 32 bytes

**The CCP stack is 32 bytes instead of 16.**

- Why: the `DU:` parser pushes two more words inside `CONVERT`. A syntax error from there in `SAVE` reached 18 bytes
  (SAVE's AF, `CONVFST`, CONVERT's HL/DE/AF, `CRLF`, `PRINTB`, `PRINT`) and overwrote `GETBACK1`, the code below the
  stack: the next DIR hung at its end. With `CONVRTO` the deepest path is 16 bytes again; the rest is margin.
- Where: `defs 32,0` in front of `CCPSTACK`.

## What the controller patches at load

The controller copies the CP/M image from its flash into the Z80's memory at cold boot, and CCP+BDOS again as warm boot
blocks (port `$05`). On the way it writes setup values into four operand bytes. Their offsets come from the assembler
maps (`tools/cpmsym.sh`, which also checks the opcodes) into `firmware/include/cpm_sym.h`; `firmware/src/cpmpatch.cpp`
applies them.

| Patch point | Instruction at | Instruction | Value (the operand byte) |
|---|---|---|---|
| `DIRWID1` | CCP `$E870` | `CP n` | DIR names per line: 3, 4, 5 or 6 |
| `DIRWID2` | CCP `$E898` | `CP n` | the same minus 1 |
| `conin_mask` | BIOS `$FAAD` | `AND n` | `$FF` (8 bit) or `$7F` (7 bit) |
| `conout_mask` | BIOS `$FAB9` | `AND n` | the same |

- The DIR widths are in CCP+BDOS, so they are written at cold boot **and at every warm boot**.
- The console masks are in the BIOS, which is loaded only at cold boot. They stay until the next reset.
- The masks apply to `CONIN` and `CONOUT`. `READER` and `PUNCH` on `TTY:` (the console) use unmasked entries, so
  XMODEM gets all 8 bits in the 7-bit setting too.
