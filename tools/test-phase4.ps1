# #######################################################################
# ###                                                                 ###
# ###           test-phase4 - acceptance of phase 4 on the board      ###
# ###                                                                 ###
# #######################################################################
# CP/M 2.2 on the SD images. Needs CPMA.DSK with PIP.COM and STAT.COM
# (tools\cpmput.c) and empty CPMB-D.DSK on the card. Writes on A: and B:
# (a file T.COM and a copy of STAT.COM, both erased again). -Baud is the
# rate the board is set to; it is not changed.
#
# Usage: powershell -NoProfile -File tools\test-phase4.ps1 -Port COM4 -Baud 115200
#        [-ExpectUsbId 'VID_1A86&PID_7523']   ('' skips the USB ID check)
# Exit code: number of failed checks (0 = all green).

param(
    [Parameter(Mandatory = $true)][string]$Port,
    [ValidateSet(9600, 115200)][int]$Baud = 115200,
    [string]$ExpectUsbId = 'VID_1A86&PID_7523',
    [string]$Avrdude = 'C:\Program Files\avrdude\avrdude.exe'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'console-lib.ps1')

Assert-UsbId
$script:sp = Open-Console $Baud
try {
    Write-Host "Board expected at $Baud baud on $Port"

    # A - cold boot into CP/M
    $script:BootKey = ''
    $up = $false
    if (Expect-Banner 'A banner' $Baud) {
        $got = Receive-Until (Cpm-Prompt 'A') 10000
        if (-not $script:timedOut -and $got.Contains('Z80M CP/M 2.2')) { Pass 'A sign-on and A>'; $up = $true }
        else { Fail 'A boot' "got '$(Show $got)'" }
    }

    if ($up) {
        # B - directory with the two programs
        $r = Cpm-Cmd 'B dir' 'DIR' 'A' 5000
        if ($null -ne $r -and $r -match 'PIP\s+COM' -and $r -match 'STAT\s+COM') { Pass 'B DIR lists PIP and STAT' }
        elseif ($null -ne $r) { Fail 'B dir' "got '$(Show $r)'" }

        # C - STAT runs and reports the free space
        $r = Cpm-Cmd 'C stat' 'STAT' 'A' 10000
        if ($null -ne $r -and $r -match 'A: R/W, Space: *(\d+)k') { Pass "C STAT: $($Matches[1])k free on A:" }
        elseif ($null -ne $r) { Fail 'C stat' "got '$(Show $r)'" }

        # D - write, find, erase
        $null = Cpm-Cmd 'D save' 'SAVE 4 T.COM' 'A' 5000
        $r1 = Cpm-Cmd 'D dir' 'DIR T.COM' 'A' 5000
        $null = Cpm-Cmd 'D era' 'ERA T.COM' 'A' 5000
        $r2 = Cpm-Cmd 'D dir after era' 'DIR T.COM' 'A' 5000
        if ($null -ne $r1 -and $r1 -match 'T\s+COM' -and $null -ne $r2 -and $r2 -match '(?i)no file') { Pass 'D SAVE, DIR, ERA on A:' }
        else { Fail 'D write' "dir '$(Show $r1)', after era '$(Show $r2)'" }

        # E - PIP copies to B:, the copy runs
        $null = Cpm-Cmd 'E pip' 'PIP B:=A:STAT.COM' 'A' 20000
        $r = Cpm-Cmd 'E dir b' 'DIR B:' 'A' 5000
        $ok = ($null -ne $r -and $r -match 'STAT\s+COM')
        $null = Cpm-Cmd 'E b' 'B:' 'B' 5000
        $r = Cpm-Cmd 'E stat from b' 'STAT' 'B' 10000
        $ok = $ok -and ($null -ne $r -and $r -match 'B: R/W, Space:')
        $null = Cpm-Cmd 'E era' 'ERA STAT.COM' 'B' 5000
        $null = Cpm-Cmd 'E a' 'A:' 'A' 5000
        if ($ok) { Pass 'E PIP B:=A:STAT.COM, the copy runs on B:' } else { Fail 'E pip' 'see above' }

        # F - a missing drive: BDOS select error, ^C recovers
        Type-Text 'E:'
        $null = Receive-Until 'E:' 2000
        Send-Text "`r"
        $got = Receive-Until 'Select' 5000
        $sel = -not $script:timedOut
        Send-Text ([string][char]3)
        $got2 = Receive-Until (Cpm-Prompt 'A') 5000
        if ($sel -and -not $script:timedOut) { Pass 'F E: gives the BDOS select error, ^C back to A>' }
        else { Fail 'F select' "got '$(Show $got)' / '$(Show $got2)'" }

        # G - warm boot at the prompt (reloads CCP+BDOS through port $05)
        Send-Text ([string][char]3)
        $got = Receive-Until (Cpm-Prompt 'A') 5000
        $promptOk = -not $script:timedOut
        $r = Cpm-Cmd 'G dir after warm boot' 'DIR' 'A' 5000
        if ($promptOk -and $null -ne $r -and $r -match 'PIP\s+COM') { Pass 'G ^C warm boot, CP/M works on' }
        else { Fail 'G warm boot' "prompt after ^C: $promptOk, got '$(Show $got)'" }
    }

    # H - M in the boot window starts the monitor
    $script:BootKey = 'M'
    if (Expect-Banner 'H banner' $Baud) {
        if (Expect-Monitor 'H monitor' 8000) { Pass 'H M in the boot window starts the monitor' }
    }
} finally {
    $script:sp.Close()
}

if ($script:failed -eq 0) { Write-Host 'ALL GREEN' } else { Write-Host "$($script:failed) check(s) failed" }
exit $script:failed
