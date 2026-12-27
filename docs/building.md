# Building

The firmware image contains everything the Z80 runs from the controller's flash: CP/M (CCP, BDOS, BIOS), the monitor
and XR/XS. So the Z80 side is built first; its results become C headers in `firmware/include/`, which the firmware
build compiles in. LS and FM are separate CP/M programs.

The generated headers are committed, so the firmware alone builds with avr-gcc only.

## Tools

| Tool | For | Note |
|---|---|---|
| avr-gcc, avr-libc, GNU make | the firmware | the Atmel/Microchip AVR 8-bit toolchain, or the `gcc-avr`/`avr-libc` packages of a Linux distribution |
| z88dk (`z88dk-z80asm`, `zcc`) | CP/M, monitor, XR/XS (z80asm); LS and FM (zcc, `+cpm -clib=sdcc_iy`) | `z80/Makefile` sets `ZCCCFG` from where `zcc` is found when it is not set. Developed with a z88dk nightly of 2 October 2025; GitHub Actions uses the `z88dk/z88dk` Docker image pinned in the workflow. Another version may or may not assemble the same bytes: `make check` tells |
| a host C/C++ compiler (gcc, g++) | `tools/bin2h` (binary -> C header), the host tests, `tools/cpmput` | on Windows for example w64devkit |
| avrdude | flashing | USBasp or another ISP programmer |
| cpmtools (optional) | reading and writing the SD images on your PC | `tools/diskdefs`, format `z80m` |

## The Z80 side

    cd z80
    make            # monitor, CP/M, XR, XS -> firmware/include/*_bin.h, cpm_sym.h; ls.com, fm.com in z80/build/
    make check      # fails when a committed header differs from a fresh build

`cpm22.z80` must assemble to exactly 5888 bytes (CCP and BDOS from `$E300` to `$F9FF`); the build checks it, and that
the BIOS buffers end below `$10000`. `cpm_sym.h` holds the addresses the controller patches at load time (DIR columns,
console bits), taken from the assembler's map by `tools/cpmsym.sh`. LS.COM and FM.COM are checked against the largest
program the CCP loads (57 728 bytes).

## The firmware

    cd firmware
    make            # build/z80m.hex, .elf, .eep, .map; prints the size

ATmega328P at 20 MHz (`F_CPU`), `-Os`. About 30 KB of the 32 KB flash are used.

Atmel Studio 7 users can open `firmware/Z80M.atsln` instead; the project lists the same sources and flags
(`tools/check-cppproj.ps1` compares it with the Makefile). It only builds (into `firmware/Release/`); flash the `.hex`
as below. Studio writes `Z80M.componentinfo.xml` and may reformat the project file when it saves; neither is needed.

## Flashing

Fuses, once for a new chip: lfuse `0xFF` (external crystal), hfuse `0xD1` (SPI programming on, **EESAVE** so that the
settings and properties survive a chip erase), efuse `0xFF`:

    avrdude -c usbasp -p m328p -U lfuse:w:0xFF:m -U hfuse:w:0xD1:m -U efuse:w:0xFF:m

The firmware:

    avrdude -c usbasp -p m328p -U flash:w:firmware/build/z80m.hex:i

On Windows, `tools/flash.ps1` does the same and refuses to flash when EESAVE is not programmed. Judge avrdude by its
exit code: it can print "done" after a failed verify.

## Host tests

    cd test/host
    make test       # every test program, then the bin2h, cpmput and cpmfile checks

The host tests compile the controller modules that do not touch the hardware (configuration, SRAM test, I/O requests,
FAT, disks, NOR flash, soft serial, CP/M patching, properties, file writing) and the parts of LS and FM without CP/M
calls (directory sort and fold, names and patterns, the entry line, FM's cursor and key decoding) with the host
compiler, against fakes of the hardware.

## Disk images for the SD card

An image is exactly 4 194 304 bytes of `E5` (an empty directory and free space). On Linux or macOS:

    for d in A B C D; do head -c 4194304 /dev/zero | tr '\000' '\345' > CPM$d.DSK; done

On Windows:

    powershell -File tools/mkdisks.ps1 -Dir E:\     # four empty images on the card in E:

`tools/cpmput.c` is a small host tool that makes images and copies files in and out of them (user 0); build it with
any C compiler, `gcc -std=c99 -o cpmput tools/cpmput.c`:

    cpmput -n CPMA.DSK          # a new empty image (4 MB of E5)
    cpmput CPMA.DSK PIP.COM     # put files (user 0)
    cpmput -l CPMA.DSK          # list
    cpmput -g CPMA.DSK PIP.COM pip.com

Copy the images onto a freshly formatted FAT32 card so they are stored contiguously.

## Release files

GitHub Actions (`.github/workflows/build.yml`) runs the host tests and builds `z80m-<version>.hex`, `LS.COM`, `FM.COM`
and `SHA256SUMS.txt` on every push; a version tag attaches them to a draft release.
