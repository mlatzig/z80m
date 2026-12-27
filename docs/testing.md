# Testing on the board

Every development phase of Z80M ended with a PowerShell script that drives the real board over its console and checks
what comes back. The scripts are in `tools/` and share `tools/console-lib.ps1`; they run on Windows PowerShell 5.1.

    powershell -NoProfile -File tools\test-phase4.ps1 -Port COM4 -Baud 115200

| Parameter | |
|---|---|
| `-Port` | the console's COM port |
| `-Baud` | the rate the board is set to (9600 or 115200) |
| `-ExpectUsbId` | the USB ID the port must have (default `VID_1A86&PID_7523`, a CH340); `''` skips the check |
| `-Avrdude` | path of avrdude, used to reset the board through the ISP programmer |
| `-SubmitFile` | phases 5 and 6: DRI's SUBMIT.COM on your PC |
| `-Port2` | phase 4c: the COM port of the second adapter on JP5 |
| `-PipFile`, `-StatFile`, `-Check`, `-BackToSd` | phase 4b: PIP.COM and STAT.COM to put on the freshly formatted flash; `-Check` only checks the files after a power cycle; `-BackToSd` only switches the medium back to the SD card |
| `-LsFile`, `-FmFile` | phases 7a/7b: the LS.COM/FM.COM to test (default `z80/build/`) |

The scripts reset the board through the USBasp, answer the setup, type CP/M commands and compare the output. Each
prints `PASS`/`FAIL` lines and ends with `ALL GREEN`; the exit code is the number of failed checks.

| Script | Checks |
|---|---|
| `test-phase0.ps1` | banner, setup menu, both baud rates, echo |
| `test-phase1.ps1` | port expanders, SRAM test, LEDs |
| `test-phase2.ps1` | monitor: memory, ports, the scratchpad, bus timing |
| `test-phase3.ps1` | disks through the monitor: sectors, write-back, format, errors |
| `test-phase4.ps1` | CP/M: DIR, STAT, SAVE, ERA, PIP, select errors, warm boot |
| `test-phase4a.ps1` | setup `I`, XR/XS round trips, retries, cancel |
| `test-phase4b.ps1` | NOR flash module: format, files, power cycle (`-Check` without formatting) |
| `test-phase4c.ps1` | the second serial port on JP5 (needs a second adapter, `-Port2`) |
| `test-phase5.ps1` | prompt, `DU:` prefixes, DIR columns, SUBMIT, DEL, 7-bit console, largest program |
| `test-phase6.ps1` | properties page, `%NAME`, PATH |
| `test-phase7a.ps1` | LS |
| `test-phase7b.ps1` | FM, through a small ANSI screen model |

What they need on the disks: PIP.COM and STAT.COM on A: (user 0); XR.COM/XS.COM (setup `I`); for phases 5 and 6 DRI's
SUBMIT.COM as a file on your PC (`-SubmitFile`; the scripts patch the copy they upload). They create and erase
their own files on A:, B: (users 0, 3, 4) and D:, and they **delete all properties**. **Drive C: is never touched** -
keep your own files there.

A full run of all scripts takes about 35 minutes at 115200 baud.
