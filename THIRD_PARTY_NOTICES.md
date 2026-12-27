# Third-Party Notices

Z80M's own code, tools, documents and board files are by Mario Latzig and licensed under the MIT licence
(`LICENSE`; scope in `NOTICE`). This file lists the third-party material that is part of the repository and the
third-party software that a built firmware image contains.

## In this repository

### CP/M 2.2 CCP and BDOS (Digital Research)

- Work: the CP/M 2.2 Console Command Processor and Basic Disk Operating System of Digital Research, as reconstructed
  from a memory image by Clark A. Calkins (1981).
- Used for: `z80/cpm22.z80` - the reconstruction with its assembler directives converted from TASM to z88dk-z80asm and
  with Z80M's changes, each marked `Z80M` in the file and listed in [`docs/cpm-changes.md`](docs/cpm-changes.md).
  `firmware/include/cpm_bin.h` holds the assembled CCP and BDOS (with Z80M's BIOS), and every firmware image contains
  it.
- License: the statement of DRDOS, Inc. (Bryan Sparks) of July 2022, "a right to use, distribute, modify, enhance, and
  otherwise make available in a nonexclusive manner CP/M and its derivatives"; full text and source in
  [`LICENSE-CPM.txt`](LICENSE-CPM.txt).

### XR and XS (XMODEM receive and send for CP/M)

- Work: XR/XS by Mats Engstrom, SmallRoomLabs (2017).
- Used for: `z80/xr.z80`, `z80/xs.z80`, `z80/xdefs.inc`, `z80/xutil.inc` - modified for Z80M (the transfer through the
  BIOS READER/PUNCH and the controller's uptime ports). `firmware/include/xr_bin.h` and `xs_bin.h` hold the assembled
  programs; every firmware image contains XR.COM and XS.COM, which the setup installs on drive A:.
- License: MIT, Copyright 2017 Mats Engstrom, SmallRoomLabs:

  > MIT License
  >
  > Copyright (c) 2017 Mats Engstrom, SmallRoomLabs
  >
  > Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
  > documentation files (the "Software"), to deal in the Software without restriction, including without limitation
  > the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
  > permit persons to whom the Software is furnished to do so, subject to the following conditions:
  >
  > The above copyright notice and this permission notice shall be included in all copies or substantial portions of
  > the Software.
  >
  > THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
  > THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  > AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
  > TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
  > SOFTWARE.

### EAGLE libraries in the board files

- Work: the libraries embedded in `hardware/z80-5.sch` and `hardware/z80-5.brd` (EAGLE 6.5.0): the EAGLE standard
  libraries `74xx-eu`, `con-harting-ml`, `crystal`, `memory-hitachi`, `microchip`, `pinhead`, `rcl`, `special`,
  `supply1`, `switch-omron`, `zilog` (CadSoft/Autodesk), and `avr-7` ("AVR Devices", version 7 of 1 August 2011, a
  third-party library of unknown origin).
- License: not covered by the MIT licence of this repository; they stay under the terms of their authors.

## Not in this repository

- **CP/M programs** (PIP, STAT, SUBMIT and others) for the disks: from the Unofficial CP/M Web Site,
  http://www.cpm.z80.de/, under the same DRDOS, Inc. statement. [`docs/testing.md`](docs/testing.md) says which ones
  the board tests need, [`docs/using.md`](docs/using.md) which byte of DRI's SUBMIT.COM Z80M patches.
- **Toolchains** used to build: avr-gcc and avr-libc, z88dk (z80asm, zcc and its libraries, which are linked into
  LS.COM and FM.COM), a host C compiler. Their licences apply to what they put into the built files (the avr-libc
  start-up and library code in the firmware; z88dk's C library in LS.COM and FM.COM).
