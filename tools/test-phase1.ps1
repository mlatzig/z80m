# #######################################################################
# ###                                                                 ###
# ###           test-phase1 - acceptance of phase 1 on the board      ###
# ###                                                                 ###
# #######################################################################
# SRAM test at boot inside the ESC window. -Baud is the rate the board is
# set to; the stored rate is not changed by this script.
#
# Usage: powershell -NoProfile -File tools\test-phase1.ps1 -Port COM4 -Baud 115200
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

    # A + B - result line, then the window of at least 2 s
    if (Expect-Banner 'A banner' $Baud) {
        $sw = [System.Diagnostics.Stopwatch]::StartNew()
        $got = Receive-Until " ms)`r`n" 4000
        if ($script:timedOut) { Fail 'A sram result' "no result line, got '$(Show $got)'" }
        elseif ($got -match 'SRAM 64K ok \((\d+) ms\)') {
            $ms = [int]$Matches[1]
            if ($ms -lt 300 -or $ms -gt 3000) { Fail 'A sram result' "test took $ms ms" }
            else { Pass "A sram ok ($ms ms)" }
        } else { Fail 'A sram result' "got '$(Show $got)'" }

        # The stopwatch starts when the banner has ARRIVED, up to ~100 ms
        # after the firmware started its window (banner time at 9600, USB
        # latency), hence 1900. LIMIT: while the RAM test itself takes more
        # than 2 s, the 2 s floor of the window is never what ends it, so this
        # check cannot catch a broken floor - it only proves the order.
        $got = Receive-Until $MonitorTitle 5000
        $t = $sw.ElapsedMilliseconds
        if ($script:timedOut) { Fail 'B window' "no monitor title, got '$(Show $got)'" }
        elseif ($t -lt 1900) { Fail 'B window' "monitor after $t ms, expected >= 1900" }
        else { Pass "B window ($t ms)" }
    }

    # C - ESC during the test aborts it and opens the setup
    if (Expect-Banner 'C banner' $Baud) {
        Send-Text ([string][char]27)
        $got = Receive-Until 'Choice: ' 3000
        if ($script:timedOut) { Fail 'C setup' "no menu, got '$(Show $got)'" }
        elseif ($got -match 'SRAM 64K') { Fail 'C setup' "test was not aborted, got '$(Show $got)'" }
        else {
            Send-Text 'Q'
            $got = Receive-Until "SRAM test skipped`r`n" 3000
            if ($script:timedOut) { Fail 'C skipped' "no 'SRAM test skipped', got '$(Show $got)'" }
            else { Pass 'C ESC aborts the test' }
            Expect-Echo 'C echo after setup' 'c1'
        }
    }
} finally {
    $script:sp.Close()
}

if ($script:failed -eq 0) { Write-Host 'ALL GREEN' } else { Write-Host "$($script:failed) check(s) failed" }
exit $script:failed
