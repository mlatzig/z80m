# #######################################################################
# ###                                                                 ###
# ###           test-phase2 - acceptance of phase 2 on the board      ###
# ###                                                                 ###
# #######################################################################
# The Z80 runs the monitor; the controller serves its I/O requests.
# -Baud is the rate the board is set to; the stored rate is not changed.
# Input is typed (5 ms per character) and every command waits for its echo
# and the next prompt.
#
# Usage: powershell -NoProfile -File tools\test-phase2.ps1 -Port COM4 -Baud 115200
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

# One dump line: "AAAA: hh hh .. hh  cccccccccccccccc" -> the 16 hex bytes.
function Dump-Bytes([string]$text, [string]$addr) {
    if ($text -cmatch "(?m)^$addr`: ((?:[0-9A-F]{2} ){15}[0-9A-F]{2})  ") { return $Matches[1] }
    return $null
}

# "AA BB .." for a byte array.
function Hex-List([byte[]]$b) { return (($b | ForEach-Object { '{0:X2}' -f $_ }) -join ' ') }

Assert-UsbId
$script:sp = Open-Console $Baud
try {
    Write-Host "Board expected at $Baud baud on $Port"

    # A - start: banner, SRAM line, monitor title and prompt
    $up = $false
    if (Expect-Banner 'A banner' $Baud) {
        $got = Receive-Until " ms)`r`n" 4000
        if ($script:timedOut -or $got -notmatch 'SRAM 64K ok') { Fail 'A sram' "no SRAM ok line, got '$(Show $got)'" }
        elseif (Expect-Monitor 'A monitor' 4000) { Pass 'A monitor started'; $up = $true }
    }

    if ($up) {
        # B - memory: M writes 16 bytes, D shows them
        $pat = [byte[]](0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF)
        $r = Monitor-Cmd 'B write' "M 8000 $(Hex-List $pat)"
        if ($null -ne $r) {
            if ($r -notmatch '\*OK') { Fail 'B write' "got '$(Show $r)'" }
            else {
                $r = Monitor-Cmd 'B dump' 'D 8000'
                if ($null -ne $r) {
                    $line = Dump-Bytes $r '8000'
                    if ($line -ceq (Hex-List $pat)) { Pass 'B M/D 16 bytes' }
                    else { Fail 'B dump' "line 8000 is '$line'" }
                }
            }
        }

        # C - fill: F fills $8110-$811F, the lines around keep their bytes
        $ok = $true
        foreach ($a in '8100', '8110', '8120') {
            $r = Monitor-Cmd 'C prepare' "M $a $(Hex-List ([byte[]](@(0x5A) * 16)))"
            if ($null -eq $r -or $r -notmatch '\*OK') { $ok = $false }
        }
        if ($ok) {
            $r = Monitor-Cmd 'C fill' 'F 8110 0010 A5'
            if ($null -ne $r -and $r -match '\*OK') {
                $r = Monitor-Cmd 'C dump' 'D 8100'
                if ($null -ne $r) {
                    $l0 = Dump-Bytes $r '8100'; $l1 = Dump-Bytes $r '8110'; $l2 = Dump-Bytes $r '8120'
                    $five = Hex-List ([byte[]](@(0x5A) * 16)); $a5 = Hex-List ([byte[]](@(0xA5) * 16))
                    if ($l0 -ceq $five -and $l1 -ceq $a5 -and $l2 -ceq $five) { Pass 'C fill 16 bytes, neighbours untouched' }
                    else { Fail 'C dump' "8100 '$l0', 8110 '$l1', 8120 '$l2'" }
                }
            } else { Fail 'C fill' "got '$(Show $r)'" }
        } else { Fail 'C prepare' 'M did not answer *OK' }

        # D - scratchpad: 128 distinct bytes out, each read back
        $bad = 0
        for ($p = 0x80; $p -le 0xFF; $p++) {
            $r = Monitor-Cmd 'D out' ('O {0:X2} {1:X2}' -f $p, ($p -bxor 0x5A))
            if ($null -eq $r -or $r -notmatch '\*OK') { $bad++ }
        }
        for ($p = 0x80; $p -le 0xFF; $p++) {
            $want = '{0:X2}: {1:X2}' -f $p, ($p -bxor 0x5A)
            $r = Monitor-Cmd 'D in' ('I {0:X2}' -f $p)
            if ($null -eq $r -or -not $r.Contains($want)) { $bad++; if ($bad -le 3) { Write-Host "  port $('{0:X2}' -f $p): '$(Show $r)'" } }
        }
        if ($bad -eq 0) { Pass 'D scratchpad 128 ports' } else { Fail 'D scratchpad' "$bad of 256 commands wrong" }

        # E - ports nobody serves: IN reads $FF, OUT leaves the scratchpad alone;
        #     console status reads $00 with nothing waiting
        $r = Monitor-Cmd 'E unknown' 'I 7F'
        if ($null -ne $r) {
            if ($r.Contains('7F: FF')) { Pass 'E unknown port reads FF' } else { Fail 'E unknown' "got '$(Show $r)'" }
        }
        $r = Monitor-Cmd 'E constat' 'I 02'
        if ($null -ne $r) {
            if ($r.Contains('02: 00')) { Pass 'E console status 00 when empty' } else { Fail 'E constat' "got '$(Show $r)'" }
        }
        $null = Monitor-Cmd 'E out unknown' 'O 7F 33'
        $r = Monitor-Cmd 'E out unknown' 'I 80'
        if ($null -ne $r) {
            if ($r.Contains(('80: {0:X2}' -f (0x80 -bxor 0x5A)))) { Pass 'E OUT to an unknown port leaves the scratchpad alone' }
            else { Fail 'E out unknown' "port 80 now '$(Show $r)'" }
        }

        # S - refused input writes nothing: F with count 0, M with an odd digit
        $five = Hex-List ([byte[]](@(0x5A) * 16))
        $null = Monitor-Cmd 'S prepare' "M 8200 $five"
        $r = Monitor-Cmd 'S fill 0' 'F 8200 0000 77'
        if ($null -ne $r -and $r -match '\*OK') {
            $r = Monitor-Cmd 'S fill 0' 'D 8200'
            if ((Dump-Bytes $r '8200') -ceq $five) { Pass 'S F with count 0 writes nothing' } else { Fail 'S fill 0' "8200 is '$(Dump-Bytes $r '8200')'" }
        } else { Fail 'S fill 0' "got '$(Show $r)'" }
        $r = Monitor-Cmd 'S odd' 'M 8200 11 2'
        if ($null -ne $r -and $r.Contains('!Syntax Error')) {
            $r = Monitor-Cmd 'S odd' 'D 8200'
            if ((Dump-Bytes $r '8200') -ceq $five) { Pass 'S M with an odd digit refused, nothing written' } else { Fail 'S odd' "8200 is '$(Dump-Bytes $r '8200')'" }
        } else { Fail 'S odd' "no syntax error, got '$(Show $r)'" }

        # H - bursts: whole lines sent in one piece, as a terminal paste does
        $bad = 0
        for ($i = 0; $i -lt 20; $i++) {
            Send-Text "I 7F`r"
            $r = Receive-Until $Prompt 1000
            if ($script:timedOut -or -not $r.Contains('7F: FF')) { $bad++ }
        }
        $pat = [byte[]](0..15 | ForEach-Object { ($_ * 37 + 11) -band 0xFF })
        Send-Text "M 8300 $(Hex-List $pat)`r"
        $r = Receive-Until $Prompt 2000
        if ($script:timedOut -or $r -notmatch '\*OK') { $bad++ }
        $r = Monitor-Cmd 'H dump' 'D 8300'
        if ((Dump-Bytes $r '8300') -cne (Hex-List $pat)) { $bad++ }
        if ($bad -eq 0) { Pass 'H 20 short lines and one 54-character line in one piece' } else { Fail 'H bursts' "$bad of 22 wrong" }

        # F - X halts, the board restarts into the monitor
        Type-Text 'X'
        $null = Receive-Until 'X' 1000
        Send-Text "`r"
        $got = Receive-Until " ms`r`n" 3000
        if ($got -match 'Z80 halted, \d+ requests in \d+ ms') {
            $got = Wait-Banner $Baud 5000
            if ($script:timedOut) { Fail 'F restart' "no banner after the halt, got '$(Show $got)'" }
            elseif (Expect-Monitor 'F restart' 6000) {
                Pass 'F X halts, board restarts into the monitor'

                # G - time per request: a fresh session, 2 s idle at the prompt,
                #     X. The count includes the title and help output, so this
                #     is an average dominated by the idle poll (IN $01 + cp +
                #     jr), not the time of one request alone.
                Start-Sleep -Milliseconds 2000
                Type-Text 'X'
                $null = Receive-Until 'X' 1000
                Send-Text "`r"
                $got = Receive-Until " ms`r`n" 3000
                if ($got -match 'Z80 halted, (\d+) requests in (\d+) ms') {
                    $n = [double]$Matches[1]; $ms = [double]$Matches[2]
                    $us = 1000 * $ms / $n
                    $txt = '{0:N1} us per request on average ({1} in {2} ms, mostly idle polls)' -f $us, $n, $ms
                    if ($us -ge 5 -and $us -le 40) { Pass "G timing $txt" } else { Fail 'G timing' $txt }
                    $null = Wait-Banner $Baud 6000
                    $null = Expect-Monitor 'G restart' 8000
                } else { Fail 'G timing' "no halted line, got '$(Show $got)'" }
            }
        } else { Fail 'F halt' "no halted line, got '$(Show $got)'" }
    }
} finally {
    $script:sp.Close()
}

if ($script:failed -eq 0) { Write-Host 'ALL GREEN' } else { Write-Host "$($script:failed) check(s) failed" }
exit $script:failed
