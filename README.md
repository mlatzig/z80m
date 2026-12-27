# Z80M

A small Z80 computer that runs CP/M 2.2 - with an ATmega328P as its whole I/O system, in your serial terminal.

![The Z80M board with the SD card module, the USB-TTL adapter and the ISP programmer](docs/images/z80m_board.jpg)

Z80M is a Z80 CPU, 64 KB of SRAM and an ATmega328P on one board. The ATmega is the Z80's only peripheral: it loads
CP/M into the SRAM, answers every Z80 I/O request (console, disks, properties) and holds the disks on an SD card or a
16 MB SPI NOR flash module. You use the computer through a terminal program on your PC (PuTTY, Tera Term, minicom)
over a USB-TTL adapter (5 V levels) - or through a standalone serial terminal (a screen and a keyboard with a serial
port at 5 V TTL levels) on the same header, without a PC.

Two machines take part, and these documents keep their names apart:

- **Z80M** - the board with the Z80, running CP/M,
- **the terminal** - your PC with a terminal program, or a standalone serial terminal.

## What it is

- A **Z80 at 8 MHz** with **64 KB SRAM** (a 128 KB chip, half used), CP/M 2.2 with **57 KB TPA** (the largest `.COM`
  is 57 728 bytes).
- An **ATmega328P at 20 MHz** as I/O controller: it serves the Z80's I/O requests through a WAIT flip-flop and two
  MCP23S17 port expanders. Every port is listed in [docs/ioreq.md](docs/ioreq.md).
- **Four CP/M drives A:-D:**, 4 MB each, as image files on a FAT32 **SD card** or on a **16 MB SPI NOR flash** module
  (the same disk format on both).
- A **console** on the ATmega's USART at **9600 or 115200 baud**, 8 bit or 7 bit.
- A **BIOS setup** in the controller (ESC at power-on): baud rate, disk medium, DIR columns, console bits, properties,
  installing XR/XS, formatting the flash.
- A **monitor** (M at power-on): memory, ports and raw disk sectors.
- **CP/M extensions** in the CCP: a `DU:` prompt and prefixes (`B3:STAT`), `%NAME` replaced by property values, a
  program search along the property `PATH`, DIR in columns. Every change to Digital Research's CCP/BDOS is listed in
  [docs/cpm-changes.md](docs/cpm-changes.md).
- **File transfer** with XMODEM: `XR` and `XS` over the console (or over a second serial port on JP5).
- Two tools: **LS** (a sorted listing with sizes and attributes) and **FM** (a two-panel file manager for ANSI
  terminals).

## What it is not

- **No clock.** CP/M 2.2 has no file dates anyway; Z80M has no RTC.
- **No graphics, no sound, no network.** Text in a terminal.
- **No flow control** on the console: pasting long text at 115200 baud can lose characters (a 64-byte receive buffer;
  see [Known limits](#known-limits)).
- **No media change:** swapping the SD card needs a reset (CP/M checks no directory: CKS 0).

## Quick start

1. **The hardware:** the Z80M board (EAGLE files and parts list in [hardware/](hardware/README.md)), an SD card module
   or the NOR flash module on JP4, a USB-TTL adapter (5 V levels) on JP3, a USBasp (or another ISP programmer) on the ISP header,
   and a **5 V supply on JP2** (the ISP header does not power the board) - [docs/hardware.md](docs/hardware.md).
2. **Fuses** (once): lfuse `0xFF`, hfuse `0xD1`, efuse `0xFF` (20 MHz crystal, EESAVE so the settings survive
   flashing).
3. **Firmware:** flash `z80m-v1.0.hex` from the [releases](../../releases), for example
   `avrdude -c usbasp -p m328p -U flash:w:z80m-v1.0.hex:i`, or build it yourself - [docs/building.md](docs/building.md).
4. **Disks:** for the SD card, four empty images `CPMA.DSK`-`CPMD.DSK` on a freshly formatted FAT32 card, each exactly
   4 194 304 bytes of `E5` - on Linux or macOS `head -c 4194304 /dev/zero | tr '\000' '\345' > CPMA.DSK` (and B, C,
   D), on Windows `tools/mkdisks.ps1` ([docs/building.md](docs/building.md#disk-images-for-the-sd-card)). The NOR flash
   module is formatted from the setup (`F`).
5. **Terminal:** 9600 baud (factory setting), 8N1, no flow control. Power on: the banner, then within about two seconds
   ESC opens the setup; set 115200 there if you like (`1`, then `S`) - it takes effect at the next reset, so switch the
   terminal then.
6. **First boot:** in the setup choose `I` (install XR.COM and XS.COM on A:) and save with `S`. CP/M starts with `A>`.
7. **Programs:** fetch the CP/M 2.2 binaries (PIP, STAT, SUBMIT, ...) from the
   [Unofficial CP/M Web Site](http://www.cpm.z80.de/) and send them with `XR NAME.COM` and the XMODEM upload of your
   terminal program; or copy them into the SD images with cpmtools. LS.COM and FM.COM from the releases the same way.

How to use the setup, CP/M on Z80M, the properties, LS and FM: [docs/using.md](docs/using.md).

## Documents

| Document | Content |
|---|---|
| [docs/using.md](docs/using.md) | power-on, setup, monitor, CP/M on Z80M, properties, file transfer, LS, FM |
| [docs/hardware.md](docs/hardware.md) | the board, its headers, the SD and NOR flash modules, wiring |
| [hardware/README.md](hardware/README.md) | the EAGLE files of the author's board and its parts list |
| [docs/ioreq.md](docs/ioreq.md) | every I/O port the controller serves to the Z80 |
| [docs/cpm-changes.md](docs/cpm-changes.md) | every change to Digital Research's CCP/BDOS |
| [docs/building.md](docs/building.md) | toolchains, building firmware and Z80 programs, host tests |
| [docs/testing.md](docs/testing.md) | the board test scripts |

## Known limits

- **No flow control** on the console: the controller's receive buffer has 64 bytes; at 115200 baud it is full after
  about 5.5 ms if CP/M does not read. Typing is no problem; a long paste can lose characters.
- **The CCP is full:** 0 bytes are left in the CCP after Z80M's changes; a further change would move the CCP one page
  down (the TPA 256 bytes smaller).
- **An I/O request takes about 18 microseconds** (the ATmega serves it in software), so a 128-byte disk record takes
  about 4 ms: floppy speed, about 30 KB/s.
- **FM:** copying when the disk or the directory runs full is implemented but not tested on the board.
- **Programs that print use `LST:`**, which goes nowhere on Z80M.

## Licences

| Part | Licence |
|---|---|
| Z80M's own work: firmware, BIOS, monitor, LS, FM, library, tools, tests, documents, board files | MIT ([LICENSE](LICENSE)) |
| CP/M 2.2 CCP and BDOS (Digital Research, reconstruction by Clark A. Calkins) in `z80/cpm22.z80`, assembled in `firmware/include/cpm_bin.h` | statement of DRDOS, Inc. of July 2022 ([LICENSE-CPM.txt](LICENSE-CPM.txt)) |
| XR/XS (Mats Engstrom, SmallRoomLabs) in `z80/xr.z80`, `xs.z80`, `xdefs.inc`, `xutil.inc`, assembled in `firmware/include/xr_bin.h`, `xs_bin.h` | MIT, text in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) |
| EAGLE libraries embedded in the board files | their authors' terms |

Scope and details: [NOTICE](NOTICE), [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## History

Z80M is the small, self-contained descendant of the author's earlier Z80 CP/M computer with AVRs for its peripherals,
described (in German) at
[mikrocontroller.net: CP/M 2.2 Selbstbaurechner (Z80) mit AVRs für externe Peripherie](https://www.mikrocontroller.net/articles/CP/M_2.2_Selbstbaurechner_(Z80)_mit_AVRs_f%C3%BCr_externe_Peripherie).
Z80M uses its main board only and drops the I/O board (displays, keyboard, PSRAM, RTC, network).
