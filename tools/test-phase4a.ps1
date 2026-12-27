# #######################################################################
# ###                                                                 ###
# ###          test-phase4a - acceptance of phase 4a on the board     ###
# ###                                                                 ###
# #######################################################################
# XMODEM over the console: setup I installs XR.COM and XS.COM on A:, files
# go to D: with XR and come back with XS, byte-exact up to the ^Z padding.
# Needs the phase 4 card (CPMA.DSK with STAT.COM, empty CPMD.DSK). Writes
# XR.COM and XS.COM on A: (they stay) and files on D: (erased again). -Baud
# is the rate the board is set to; it is not changed.
#
# Usage: powershell -NoProfile -File tools\test-phase4a.ps1 -Port COM4 -Baud 115200
#        [-SkipTimeout]   (check E waits about 60 s)
#        [-ExpectUsbId 'VID_1A86&PID_7523']   ('' skips the USB ID check)
# Exit code: number of failed checks (0 = all green).

param(
    [Parameter(Mandatory = $true)][string]$Port,
    [ValidateSet(9600, 115200)][int]$Baud = 115200,
    [switch]$SkipTimeout,
    [string]$ExpectUsbId = 'VID_1A86&PID_7523',
    [string]$Avrdude = 'C:\Program Files\avrdude\avrdude.exe'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'console-lib.ps1')


# Setup I, save (S), boot: the install line, then A>. (Q would discard
# I; S saves the unchanged settings again, which is harmless.)
function Install-Boot([string]$name) {
    if ($null -eq (Open-Setup $name $Baud)) { return $false }
    $m = Menu-Key $name 'I'
    if ($null -eq $m -or -not $m.Contains((Menu-Item 'Install XR.COM, XS.COM on A:') + 'yes')) { Fail $name "menu does not show yes, got '$(Show $m)'"; return $false }
    Send-Text 'S'
    $got = Receive-Until 'XR.COM, XS.COM installed on A:' 20000
    if ($script:timedOut) { Fail $name "no install line, got '$(Show $got)'"; return $false }
    $got = Receive-Until (Cpm-Prompt 'A') 10000
    if ($script:timedOut) { Fail $name "no A> after the install, got '$(Show $got)'"; return $false }
    return $true
}

# Free space of A: by STAT, -1 on an error.
function Space-A([string]$name) {
    $r = Cpm-Cmd $name 'STAT' 'A' 10000
    if ($null -ne $r -and $r -match 'A: R/W, Space: *(\d+)k') { return [int]$Matches[1] }
    return -1
}



Assert-UsbId
$script:sp = Open-Console $Baud
try {
    Write-Host "Board expected at $Baud baud on $Port"
    $script:BootKey = ''

    # A0 - I then Q installs nothing (Q discards every choice)
    if ($null -ne (Open-Setup 'A0 quit' $Baud)) {
        $null = Menu-Key 'A0 quit' 'I'
        Send-Text 'Q'
        $got = Receive-Until (Cpm-Prompt 'A') 20000
        if ($script:timedOut) { Fail 'A0 quit' "no A> after Q, got '$(Show $got)'" }
        elseif ($got.Contains('installed')) { Fail 'A0 quit' "an install line after Q: '$(Show $got)'" }
        else { Pass 'A0 setup I then Q: nothing installed (Q discards I)' }
    }

    # A - install from the setup, twice
    $up = $false
    if (Install-Boot 'A install') {
        $r = Cpm-Cmd 'A dir' 'DIR' 'A' 5000
        $space1 = Space-A 'A stat'
        if ($null -ne $r -and $r -match 'XR\s+COM' -and $r -match 'XS\s+COM' -and $space1 -ge 0) {
            if (Install-Boot 'A reinstall') {
                $r = Cpm-Cmd 'A dir again' 'DIR' 'A' 5000
                $space2 = Space-A 'A stat again'
                $once = ([regex]::Matches($r, 'XR\s+COM').Count -eq 1) -and ([regex]::Matches($r, 'XS\s+COM').Count -eq 1)
                if ($once -and $space2 -eq $space1) { Pass "A setup I installs XR/XS, a second install replaces them ($space1 k free)"; $up = $true }
                else { Fail 'A reinstall' "dir '$(Show $r)', space $space1 k -> $space2 k" }
            }
        } else { Fail 'A install' "dir '$(Show $r)'" }
    }

    if ($up) {
        # B - round trips
        $ok = (Round-Trip 'B 128 B' (Text-Data 128))
        $ok = (Round-Trip 'B 1000 B' (Text-Data 1000)) -and $ok
        $ok = (Round-Trip 'B 40000 B' (Text-Data 40000)) -and $ok
        $ok = (Round-Trip 'B binary 4096 B' (Binary-Data 4096)) -and $ok

        # C - a packet with a bad checksum is NAKed and sent again
        $null = Round-Trip 'C retry' (Text-Data 1000) 2

        # D - the sender cancels: XR deletes the file
        if ($null -ne (Cpm-Start 'D cancel' 'XR D:C.BIN' $GoXr 5000)) {
            $s = Xmodem-Send (Text-Data 1000) 0 3
            $got = Receive-Until (Cpm-Prompt 'A') 15000
            $r = Cpm-Cmd 'D dir' 'DIR D:C.BIN' 'A' 5000
            if ($s.Result -eq 'cancelled' -and $got.Contains('Cancelled') -and $null -ne $r -and $r -match '(?i)no file') { Pass 'D CAN from the sender: Cancelled, no file left' }
            else { Fail 'D cancel' "send $($s.Result), got '$(Show $got)', dir '$(Show $r)'" }
        }

        # E - no sender: NAK about every 3 s, gives up after about 60 s
        if (-not $SkipTimeout -and ($null -ne (Cpm-Start 'E timeout' 'XR D:E.BIN' $GoXr 5000))) {
            $sw = [System.Diagnostics.Stopwatch]::StartNew()
            $times = @()
            $text = ''
            while ($sw.ElapsedMilliseconds -lt 80000 -and -not $text.Contains('timeout')) {
                $c = Read-Byte 1000
                if ($c -eq $X_NAK) { $times += $sw.ElapsedMilliseconds } elseif ($c -ge 0) { $text += [string][char]$c }
            }
            $script:carry = ''
            $got = Receive-Until (Cpm-Prompt 'A') 5000
            $total = $sw.ElapsedMilliseconds
            $step = if ($times.Count -gt 1) { ($times[-1] - $times[0]) / ($times.Count - 1) } else { 0 }
            $info = "$($times.Count) NAKs, $([int]$step) ms apart, $([int]($total / 1000)) s"
            if ($text.Contains('No sender - timeout') -and $times.Count -eq 20 -and $step -gt 2500 -and $step -lt 3500) { Pass "E no sender: $info" }
            else { Fail 'E timeout' "$info, text '$(Show $text)'" }
        }

        # F - IOBYTE: RDR: elsewhere -> not available; back to TTY: -> works
        $null = Cpm-Cmd 'F stat ptr' 'STAT RDR:=PTR:' 'A' 10000
        $dev = Cpm-Cmd 'F stat dev' 'STAT DEV:' 'A' 10000
        $r = Cpm-Cmd 'F xr' 'XR D:F.BIN' 'A' 5000
        $null = Cpm-Cmd 'F stat tty' 'STAT RDR:=TTY:' 'A' 10000
        if ($null -ne $dev -and $dev -match 'RDR: is PTR:' -and $null -ne $r -and $r.Contains('not available')) {
            if (Round-Trip 'F back on TTY:' (Text-Data 128)) { Pass 'F STAT RDR:=PTR: stops XR, RDR:=TTY: brings it back' }
        } else { Fail 'F iobyte' "dev '$(Show $dev)', xr '$(Show $r)'" }
    }
} finally {
    $script:sp.Close()
}

if ($script:failed -eq 0) { Write-Host 'ALL GREEN' } else { Write-Host "$($script:failed) check(s) failed" }
exit $script:failed
