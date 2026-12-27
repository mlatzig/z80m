# The author's board: Z80 (V5) main board

This folder holds the EAGLE design files of the main board of the author's Z80 computer, "Z80 (V5)". Z80M was
developed and tested on it. The board carries the Z80, the SRAM, the ATmega328P controller and two MCP23S17 port
expanders; everything else (disk module, USB-TTL adapter) plugs onto its headers - see
[`docs/hardware.md`](../docs/hardware.md).

The original computer also had an I/O board (displays, keyboard, more memory, clock, network); **Z80M uses the main board
only**, exactly as drawn: no cuts, no extra wires.

| File | Content |
|---|---|
| [`z80-5.sch`](z80-5.sch) | schematic (EAGLE 6.5.0, XML) |
| [`z80-5.brd`](z80-5.brd) | board layout (EAGLE 6.5.0, XML), 100.0 mm x 90.2 mm |
| [`z80-5.pdf`](z80-5.pdf) | schematic as PDF (exported from EAGLE) |

The files should open in EAGLE 6.5 or later and in tools that import EAGLE XML files (for example KiCad). All
libraries are embedded in the files; you need no extra library. There are no Gerber files.

## Parts

Taken from the schematic.

| Part | Value | Note |
|---|---|---|
| IC1 | ATmega328P | the I/O controller; the schematic symbol is MEGA48/88/168-PU (same DIP-28 pinout) |
| IC2 | Z80 CPU | DIP-40; Z84C0020PEC on the author's board (the symbol's value says Z80-6MHz, the clock is 8 MHz) |
| IC3, IC4 | MCP23S17-E/SP | SPI port expanders, DIP-28: IC3 the address bus, IC4 the Z80 control lines, the LED and JP5 |
| IC5 | 74HC74 | the WAIT flip-flop (DIP-14) |
| IC6 | 628128 | 128 K x 8 SRAM, DIP-32 (A16 on GND: 64 KB used) |
| QG1 | 8 MHz | crystal oscillator (DIP-14 can), the Z80 clock |
| Q1 | 20 MHz | crystal of the ATmega |
| C1, C2 | 22 pF | load capacitors of Q1 |
| C3, C5-C10 | 100 nF | decoupling |
| C4 | 1 µF | electrolytic, supply |
| R1 | 10 kΩ | pull-up of the reset line |
| R4 | 10 kΩ | pull-up of the expanders' chip select (PB2) |
| R2, R3 | 470 Ω | series resistors of the duo LED |
| D1 | duo LED | red and green, both used (error, activity) |
| S1 | reset button | resets the ATmega, the expanders and the Z80 |
| J1 | ISP | 6-pin AVR ISP header (ML6) |
| JP1 | RESET | 2-pin header: reset to GND (an external reset button) |
| JP2 | PWR | 2-pin header, 5 V supply |
| JP3 | SERIAL | 3-pin header: RXD, TXD, GND - the console |
| JP4 | CS | 6-pin header: VCC, SCK, MOSI, CS, MISO, GND - the disk module |
| JP5 | IO | 10-pin header: VCC, IC4 GPB0-7, GND - the optional second serial port, otherwise free |

## Licence

The design files are part of Z80M and licensed under the MIT licence ([`LICENSE`](../LICENSE)), except the EAGLE
libraries embedded in them: the EAGLE standard libraries (`74xx-eu`, `con-harting-ml`, `crystal`, `memory-hitachi`,
`microchip`, `pinhead`, `rcl`, `special`, `supply1`, `switch-omron`, `zilog`) and `avr-7` ("AVR Devices", version 7 of
1 August 2011, a third-party library of unknown origin) stay under their authors' terms - see
[`NOTICE`](../NOTICE) and [`THIRD_PARTY_NOTICES.md`](../THIRD_PARTY_NOTICES.md).
