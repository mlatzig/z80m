# Using Z80M

## Power-on

The controller prints its banner at the stored console rate (9600 baud on a new board):

    Z80M v1.0 (c) 2026 Mario Latzig  -  115200 baud  -  press ESC for setup, M for monitor

For at least two seconds it tests the SRAM and waits for a key:

- **ESC** opens the setup,
- **M** starts the monitor instead of CP/M,
- nothing: CP/M starts and shows `A>`.

Then it reports the disk medium (for example `SD 15193 MB, disks A B C D` or `Flash C22019, 16 MB, disks A B C D`),
loads CP/M into the
SRAM with the Z80 held in reset, and releases the Z80. The reset button S1 restarts the whole board.

If the board does not answer at your terminal's rate, try the other one: there are only 9600 and 115200.

## The setup

    Z80M setup

      1  Baud rate ...................... 115200
      2  Disk medium .................... SD card
      3  Soft serial (JP5) .............. off
      4  DIR names per line ............. 4
      5  Console bits ................... 8
      6  Properties ..................... 2 of 31
      I  Install XR.COM, XS.COM on A: ... no
      F  Format NOR flash at this boot .. no
      D  Load defaults
      S  Save and exit
      Q  Quit without saving

| Key | |
|---|---|
| `1` | 9600 or 115200 baud; takes effect after the next reset |
| `2` | SD card or NOR flash module on JP4 |
| `3` | a second serial port on JP5 (pin 2 TX, pin 3 RX, 9600 baud) for the CP/M devices `RDR:`/`PUN:` (`UR1:`/`UP1:`) |
| `4` | DIR shows 3, 4, 5 or 6 names per line |
| `5` | 7 bit: the console clears bit 7 in both directions (for terminals that show 8-bit bytes as garbage) |
| `6` | the properties page (below) |
| `I` | install XR.COM and XS.COM on A: at this boot (an existing copy is replaced) |
| `F` | format the NOR flash module at this boot (asks first; all data is lost) |
| `D` | factory settings (the properties are not touched) |
| `S` | save the settings, carry out `I`/`F`, start |
| `Q` | start without saving; `I` and `F` are dropped too |

The settings live in the ATmega's EEPROM with a CRC; an invalid block gives the factory settings.

## The monitor

Press **M** at power-on. `H` lists the commands:

| Command | |
|---|---|
| `D [XXXX]` | dump memory |
| `M XXXX AA BB ...` | write memory |
| `F XXXX NNNN VV` | fill memory |
| `N [X]` | select disk A-D |
| `L XXXX TTTT SS [NN]` | load sectors of the selected disk into memory |
| `S XXXX TTTT SS [NN]` | save memory into sectors |
| `Y X` | format a disk (empties its directory) |
| `I PP` / `O PP VV` | read / write an I/O port |
| `X` | halt; the controller restarts the board |

## CP/M on Z80M

CP/M 2.2 with Digital Research's CCP and BDOS and a Z80M BIOS. The CCP has a few additions, all listed in
[cpm-changes.md](cpm-changes.md):

- **The prompt shows the user area:** `A>` for user 0, `B3>` for drive B: user 3.
- **`DU:` prefixes:** `B3:` alone moves to B: user 3; `B3:STAT` runs STAT from B: user 3 and comes back; `TYPE
  B3:X.TXT` reads from there. Users 0-15; `A16:` is an error. A name such as `H20.TMP` stays a file name.
- **DIR in columns:** 3-6 names per line (setup `4`).
- **`%NAME`** in a command line is replaced by the value of the property NAME before the line runs; `%%` gives `%`;
  an unknown name stays as typed. A line longer than 127 characters after the replacement gives `Too long` and runs
  nothing.
- **`PATH`:** a program that is not found in the current drive and user area is searched in the entries of the
  property PATH, for example `PATH=A0,C0` (drive A-D, user 0-15). A typed prefix (`B3:STAT`) searches nowhere else.
  Name only drives that exist: an entry for a drive without a disk (an SD card without `CPMC.DSK`, for example) ends
  the search with CP/M's select error, as typing `C:` would.
- **SUBMIT:** the CCP reads `$$$.SUB` from A:, as Digital Research's CCP does. DRI's SUBMIT.COM writes it to the current
  drive; change the byte at file offset `$04BB` of SUBMIT.COM from `00` to `01` so that it writes to A:.
- **DEL** erases the last character like BS.

### Drives

Four drives A:-D:, 4 MB each: 1024 tracks of 32 sectors of 128 bytes, 4 KB blocks, 1024 directory entries, no system
tracks. CP/M itself is not on the disks (the controller carries it in its flash), so the whole disk is for files. The
same format on the SD card (files `CPMA.DSK`-`CPMD.DSK`, each 4 194 304 bytes, contiguous, in the root directory of a
FAT32 card) and on the NOR flash.

**Do not swap the SD card while CP/M runs:** CP/M does not notice a new card and would write the old directory onto it.
Reset after a swap.

### Properties

Up to 31 named values in the controller's EEPROM, set on the setup page `6`:

    NAME=VALUE    sets (the name is upper-cased as you type it, the value is kept as typed)
    NAME=         deletes
    Enter         back to the menu

Names: 1-8 characters `A-Z 0-9 _`. Values: up to 24 characters. Properties survive power-off and flashing.

| Property | Used by |
|---|---|
| `PATH` | the CCP's program search: `A0,C0` |
| `COLS`, `ROWS` | LS and FM: the terminal's width and height |
| `FM_LEFT`, `FM_RIGHT` | FM: the panels' start areas (`C`, `B3`) |
| any other | `%NAME` in command lines |

A value used as a file name (`TYPE %F`) must be typed in upper case, as CP/M file names are.

### File transfer

`XR NAME.TYP` receives a file with XMODEM (checksum, 128-byte packets), `XS NAME.TYP` sends one. Start the transfer in
your terminal program (PuTTY has none - use Tera Term, ExtraPuTTY or `sx`/`rx` with minicom) after the line
`start the XMODEM upload now` (or `download now`). They work over the console (the CP/M devices `RDR:` and `PUN:`
on `TTY:`); with setup `3` and `STAT RDR:=UR1:`, `STAT PUN:=UP1:` they use the second serial port on JP5 (9600 baud)
instead, `STAT RDR:=TTY:` brings them back.

For the SD card, cpmtools on your PC read and write the images directly (`tools/diskdefs`, format `z80m`).

## LS

    LS                 the current drive and user
    LS B:  LS B3:      another drive, user
    LS *.COM           a pattern
    LS B3:*.TXT        both

One line per file, sorted: name, size, `R/O`, `SYS`, `ARC`; SYS files included (DIR hides them); a sum line at the
end. `ROWS` (property) turns on a pager (`-- more --`, ^C ends); without it ^S holds and ^C ends the listing. `COLS`
moves the size and the attributes right, up to column 50.

## FM

A two-panel file manager for **ANSI/VT100 terminals** (PuTTY, Tera Term, minicom). The screen size comes from `COLS`
(64-132) and `ROWS` (8-60), 80 x 24 when they are not set.

| Key | |
|---|---|
| Up / `^E`, Down / `^X` | cursor |
| PgUp / `^R`, PgDn / `^C` | a page |
| Tab | the other panel |
| Space | mark / unmark, cursor down |
| `^K C` | copy the marked files (or the one under the cursor) to the other panel; an existing file asks `(Y/N/A)` |
| `^K D` | delete, after `(Y/N)`; R/O files are kept |
| `^K R` | rename the file under the cursor |
| `^K A` | `R` toggles R/O, `S` toggles SYS |
| `^K F` | mark the files matching a pattern (`*.COM`); an empty pattern clears the marks |
| `^K U` | another drive and user for this panel (`B3`, `D:`; a letter alone is user 0) |
| `^K E` | read both panels again |
| `^K Q` | quit |
| ESC | cancels a question or an input |

The second key after `^K` may be upper or lower case. Reading a directory takes about a second (CP/M reads all 1024
entries).
