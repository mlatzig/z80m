# #######################################################################
# ###                                                                 ###
# ###          test-phase4b - acceptance of phase 4b on the board     ###
# ###                                                                 ###
# #######################################################################
# NOR flash module on JP4 instead of the SD module. ERASES THE FLASH: the
# setup switches the medium to NOR flash and formats it; the boot then
# installs XR/XS, and PIP.COM and STAT.COM come onto A: with XR (from
# -PipFile/-StatFile). After this script: test-phase4a, test-phase4 and
# test-phase3 on the flash.
#
#   -Check      no format: only check that A: still holds PIP, STAT, XR,
#               XS (after the user's power cycle)
#   -BackToSd   no format: only switch the medium back to the SD card
#
# Usage: powershell -NoProfile -File tools\test-phase4b.ps1 -Port COM4 -Baud 115200
#        -PipFile <PIP.COM> -StatFile <STAT.COM> [-Check] [-BackToSd]
#        [-ExpectUsbId 'VID_1A86&PID_7523']   ('' skips the USB ID check)
# Exit code: number of failed checks (0 = all green).

param(
    [Parameter(Mandatory = $true)][string]$Port,
    [ValidateSet(9600, 115200)][int]$Baud = 115200,
    [string]$PipFile = '',
    [string]$StatFile = '',
    [switch]$Check,
    [switch]$BackToSd,
    [string]$ExpectUsbId = 'VID_1A86&PID_7523',
    [string]$Avrdude = 'C:\Program Files\avrdude\avrdude.exe'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'console-lib.ps1')

$MediumNor = (Menu-Item 'Disk medium') + 'NOR flash'
$MediumSd = (Menu-Item 'Disk medium') + 'SD card'
$FlashLine = 'Flash [0-9A-F]{6}, \d+ MB'
$MsFormat = 600000            # format: typ. 100 s on the Macronix, at most about 8.5 min

# Setup: medium to $want (toggle with 2), optionally ask for a format, save.
# Returns $true, or $null and a FAIL.
function Setup-Medium([string]$name, [string]$want, [bool]$format) {
    $m = Open-Setup $name $Baud
    if ($null -eq $m) { return $null }
    if (-not $m.Contains($want)) { $m = Menu-Key $name '2' }
    if ($null -eq $m -or -not $m.Contains($want)) { Fail $name "menu does not show '$want', got '$(Show $m)'"; return $null }
    if ($format) {
        Send-Text 'F'
        $q = Receive-Until '(Y/N)? ' 3000
        if ($script:timedOut) { Fail $name "no format question, got '$(Show $q)'"; return $null }
        Send-Text 'Y'
        $m = Receive-Until 'Choice: ' 3000
        if ($script:timedOut -or -not $m.Contains((Menu-Item 'Format NOR flash at this boot') + 'yes')) { Fail $name "format not chosen, got '$(Show $m)'"; return $null }
    }
    Send-Text 'S'
    $got = Receive-Until 'takes effect after reset.' 3000
    if ($script:timedOut) { Fail $name "no save message, got '$(Show $got)'"; return $null }
    return $true
}

# Puts a host file onto a CP/M disk with XR.
function Put-File([string]$name, [string]$path, [string]$target) {
    $data = [System.IO.File]::ReadAllBytes($path)
    if (-not (Put-Data $name $data $target)) { return $false }
    Write-Host "     $target $($data.Length) B in $($script:putMs) ms"
    return $true
}

Assert-UsbId
$script:sp = Open-Console $Baud
try {
    Write-Host "Board expected at $Baud baud on $Port"
    $script:BootKey = ''

    if ($BackToSd) {
        if ($null -ne (Setup-Medium 'back to SD' $MediumSd $false)) { Pass 'medium set back to SD card' }
    } elseif ($Check) {
        if (Expect-Banner 'G banner' $Baud) {
            $got = Receive-Until (Cpm-Prompt 'A') 15000
            $r = Cpm-Cmd 'G dir' 'DIR' 'A' 5000
            $ok = (-not $script:timedOut) -and ($got -match $FlashLine) -and ($null -ne $r)
            foreach ($f in 'PIP', 'STAT', 'XR', 'XS') { $ok = $ok -and ($r -match "$f\s+COM") }
            if ($ok) { Pass 'G files on the flash after the power cycle' } else { Fail 'G power' "boot '$(Show $got)', dir '$(Show $r)'" }
            # the spare entry: written again at start if a format of D: removed it
            $s = Cpm-Cmd 'G stat d' 'STAT D:' 'A' 10000
            if ($null -ne $s -and $s -match '4060k' -and -not $got.Contains('disabled')) { Pass 'G spare block held on D: (4060k)' }
            else { Fail 'G spare' "boot '$(Show $got)', stat '$(Show $s)'" }
        }
    } else {
        if (-not $PipFile -or -not $StatFile) { throw '-PipFile and -StatFile are needed' }

        # A - setup: NOR flash, format; the boot formats and installs XR/XS
        $up = $false
        if ($null -ne (Setup-Medium 'A setup' $MediumNor $true)) {
            $sw = [System.Diagnostics.Stopwatch]::StartNew()
            $got = Receive-Until 'XR.COM, XS.COM installed on A:' $MsFormat
            $fmt = $sw.ElapsedMilliseconds
            $boot = Receive-Until (Cpm-Prompt 'A') 15000
            if (-not $script:timedOut -and $got -match "$FlashLine, formatting\.+ done, disks A B C D") {
                Pass "A medium NOR flash, formatted in $([int]($fmt / 1000)) s, XR/XS installed, A>"
                $up = $true
            } else { Fail 'A format' "got '$(Show $got)' / '$(Show $boot)'" }
        }

        if ($up) {
            # B - XR/XS there
            $r = Cpm-Cmd 'B dir' 'DIR' 'A' 5000
            if ($null -ne $r -and $r -match 'XR\s+COM' -and $r -match 'XS\s+COM') { Pass 'B DIR lists XR and XS' }
            else { Fail 'B dir' "dir '$(Show $r)'" }

            # C - PIP and STAT with XR, STAT runs
            $ok = (Put-File 'C pip' $PipFile 'PIP.COM') -and (Put-File 'C stat' $StatFile 'STAT.COM')
            $r = Cpm-Cmd 'C stat run' 'STAT' 'A' 10000
            if ($ok -and $null -ne $r -and $r -match 'A: R/W, Space:') { Pass 'C PIP.COM and STAT.COM put with XR, STAT runs' }
            else { Fail 'C files' "stat '$(Show $r)'" }

            # D - D: 4 KB less than on the SD card (the spare block)
            $s = Cpm-Cmd 'D stat d' 'STAT D:' 'A' 10000
            if ($null -ne $s -and $s -match '4060k') { Pass 'D STAT D: shows 4060k (4064k less the spare block)' }
            else { Fail 'D spare' "stat '$(Show $s)'" }
        }
    }
} finally {
    $script:sp.Close()
}

if ($script:failed -eq 0) { Write-Host 'ALL GREEN' } else { Write-Host "$($script:failed) check(s) failed" }
exit $script:failed
