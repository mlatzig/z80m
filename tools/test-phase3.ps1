# #######################################################################
# ###                                                                 ###
# ###           test-phase3 - acceptance of phase 3 on the board      ###
# ###                                                                 ###
# #######################################################################
# SD card with CPMA.DSK .. CPMD.DSK (tools\mkdisks.ps1), driven through the
# monitor commands N, L, S, Y. Writes only inside the images and never
# into a file: tracks 1021 and 1022 of every disk (1023 of D: is the
# NOR flash's spare sector), which stay
# free unless a disk is full; the write-back and format checks use D:,
# whose directory Y empties - so keep D: free of files (A: holds the
# phase 4 programs). -Baud is the rate the board is set to; not changed.
#
# Usage: powershell -NoProfile -File tools\test-phase3.ps1 -Port COM4 -Baud 115200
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

$Disks = 'A', 'B', 'C', 'D'
$Tracks = '03FD', '03FE'	# free unless a disk is full (not 1023: the flash spare on D:)

# The byte written to disk $d, track index $t, sector 5 or 6.
function Pattern([int]$d, [int]$t, [int]$s) { return (0x10 * ($d + 1) + 4 * $t + $s) -band 0xFF }

# One dump line "AAAA: hh .. hh  ..." -> the 16 hex bytes.
function Dump-Bytes([string]$text, [string]$addr) {
    if ($text -cmatch "(?m)^$addr`: ((?:[0-9A-F]{2} ){15}[0-9A-F]{2})  ") { return $Matches[1] }
    return $null
}

# Sector $s of track $trk on the current disk: all 128 bytes equal $v? (via $8100)
function Sector-Is([string]$name, [string]$trk, [int]$s, [int]$v) {
    $null = Monitor-Cmd $name 'F 8100 0080 00'
    $r = Monitor-Cmd $name ('L 8100 {0} {1:X2}' -f $trk, $s)
    if ($null -eq $r -or $r -notmatch '\*OK') { return $false }
    $r = Monitor-Cmd $name 'D 8100'
    if ($null -eq $r) { return $false }
    $want = ((1..16) | ForEach-Object { '{0:X2}' -f $v }) -join ' '
    foreach ($a in '8100', '8170') {
        if ((Dump-Bytes $r $a) -cne $want) { return $false }
    }
    return $true
}

# Writes value $v into sector $s of track $trk on the current disk (via $8100).
function Sector-Write([string]$name, [string]$trk, [int]$s, [int]$v) {
    $null = Monitor-Cmd $name ('F 8100 0080 {0:X2}' -f $v)
    $r = Monitor-Cmd $name ('S 8100 {0} {1:X2}' -f $trk, $s)
    return ($null -ne $r -and $r -match '\*OK')
}

# All patterns of all disks still there?
function Patterns-Ok([string]$name) {
    $bad = 0
    for ($d = 0; $d -lt 4; $d++) {
        $null = Monitor-Cmd $name "N $($Disks[$d])"
        for ($t = 0; $t -lt $Tracks.Count; $t++) {
            foreach ($s in 5, 6) {
                if (-not (Sector-Is $name $Tracks[$t] $s (Pattern $d $t $s))) { $bad++ }
            }
        }
    }
    return $bad
}

Assert-UsbId
$script:sp = Open-Console $Baud
try {
    Write-Host "Board expected at $Baud baud on $Port"

    # A - start line with all four disks
    $up = $false
    if (Expect-Banner 'A banner' $Baud) {
        $got = Receive-Until $MonitorTitle 8000
        if ($got -match '(SD \d+ MB|Flash [0-9A-F]{6}, \d+ MB), disks A B C D') { Pass "A $($Matches[1]), disks A B C D" }
        else { Fail 'A disks' "got '$(Show $got)'" }
        $null = Receive-Until $Prompt 3000
        $up = -not $script:timedOut
    }

    if ($up) {
        # B - write two neighbouring sectors (one SD block) on tracks 1021 and 1022 of every disk, read back
        $bad = 0
        for ($d = 0; $d -lt 4; $d++) {
            $null = Monitor-Cmd 'B select' "N $($Disks[$d])"
            for ($t = 0; $t -lt $Tracks.Count; $t++) {
                foreach ($s in 5, 6) {
                    if (-not (Sector-Write 'B write' $Tracks[$t] $s (Pattern $d $t $s))) { $bad++ }
                }
            }
        }
        $bad += Patterns-Ok 'B read'
        if ($bad -eq 0) { Pass 'B 16 sectors written and read back on A-D' } else { Fail 'B round trip' "$bad of 32 steps wrong" }

        # C - persistence: X halts (the controller flushes), the board restarts
        Type-Text 'X'
        $null = Receive-Until 'X' 1000
        Send-Text "`r"
        $null = Wait-Banner $Baud 6000
        if (Expect-Monitor 'C restart' 8000) {
            $bad = Patterns-Ok 'C read'
            if ($bad -eq 0) { Pass 'C patterns survive X and the restart' } else { Fail 'C persistence' "$bad of 16 sectors wrong" }
        }

        # W - write-back without a sync, through the ports, on D: (kept free of
        #     files): the scratchpad holds sector 5 of track 1021 (loaded with
        #     L); OUT $08 writes it to sector 7 (flushed by X before the
        #     restart) and to sector 8 (flushed by the 1 s idle rule, then a
        #     hard reset that skips every flush)
        $want = Pattern 3 0 5
        $null = Monitor-Cmd 'W select' 'N D'
        $null = Monitor-Cmd 'W load' 'L 8100 03FD 05'
        foreach ($cmd in 'O 09 03', 'O 0A 03', 'O 0B FD', 'O 0C 00', 'O 0D 07', 'O 08 00') { $null = Monitor-Cmd 'W out' $cmd }
        Type-Text 'X'
        $null = Receive-Until 'X' 1000
        Send-Text "`r"
        $null = Wait-Banner $Baud 6000
        $ok7 = (Expect-Monitor 'W restart' 8000) -and ($null -ne (Monitor-Cmd 'W select' 'N D')) -and (Sector-Is 'W check' '03FD' 7 $want)
        if ($ok7) { Pass 'W write-back flushed before the HALT restart' } else { Fail 'W halt flush' 'sector 7 of track 1021 not written' }
        $null = Monitor-Cmd 'W load' 'L 8100 03FD 05'
        foreach ($cmd in 'O 09 03', 'O 0A 03', 'O 0B FD', 'O 0C 00', 'O 0D 08', 'O 08 00') { $null = Monitor-Cmd 'W out' $cmd }
        Start-Sleep -Milliseconds 1500
        Reset-Board
        $null = Wait-Banner $Baud 6000
        $ok8 = (Expect-Monitor 'W reset' 8000) -and ($null -ne (Monitor-Cmd 'W select' 'N D')) -and (Sector-Is 'W check' '03FD' 8 $want)
        if ($ok8) { Pass 'W write-back flushed after 1 s idle (survives a hard reset)' } else { Fail 'W idle flush' 'sector 8 of track 1021 not written' }

        # D - errors
        $r = Monitor-Cmd 'D disk' 'N E'
        $ok = ($null -ne $r -and $r.Contains('!Syntax Error'))
        $null = Monitor-Cmd 'D select' 'N A'
        $r = Monitor-Cmd 'D track' 'L 8100 0400 00'
        $ok = $ok -and ($null -ne $r -and $r.Contains('!Disk Error 03'))
        $r = Monitor-Cmd 'D status' 'I 0E'
        $ok = $ok -and ($null -ne $r -and $r.Contains('0E: 03'))
        # the firmware's own checks, past the monitor's parser: disk 4, sector 32
        foreach ($cmd in 'O 09 04') { $null = Monitor-Cmd 'D ports' $cmd }
        $r = Monitor-Cmd 'D disk 4' 'I 08'
        $ok = $ok -and ($null -ne $r -and $r.Contains('08: 02'))
        foreach ($cmd in 'O 09 00', 'O 0A 00', 'O 0B 00', 'O 0C 00', 'O 0D 20') { $null = Monitor-Cmd 'D ports' $cmd }
        $r = Monitor-Cmd 'D sector 32' 'I 08'
        $ok = $ok -and ($null -ne $r -and $r.Contains('08: 03'))
        if ($ok) { Pass 'D errors: disk E/track 1024 (monitor), disk 4 = 02 and sector 32 = 03 (ports)' } else { Fail 'D errors' 'see above' }

        # E - format disk D: a pattern put into its directory (track 1) is
        #     gone, its data track 1022 is kept
        $null = Monitor-Cmd 'E select' 'N D'
        $null = Sector-Write 'E prepare' '0001' 3 0x77
        Type-Text 'Y D'
        $null = Receive-Until 'Y D' 1000
        Send-Text "`r"
        $got = Receive-Until '(Y/N)? ' 2000
        Send-Text 'Y'
        $got = Receive-Until $Prompt 15000
        $null = Monitor-Cmd 'E select' 'N D'
        if ($got -match '\*OK' -and (Sector-Is 'E dir' '0001' 3 0xE5) -and (Sector-Is 'E data' '03FE' 5 (Pattern 3 1 5))) {
            Pass 'E Y D: directory E5, data track untouched'
        } else { Fail 'E format' "got '$(Show $got)'" }

        # F - speed: 255 sectors (32 KB) read into $1000-$8F7F (below the
        #     monitor at $D000, which a load to $8000 would overwrite)
        Type-Text 'L 1000 0000 00 FF'
        $null = Receive-Until 'L 1000 0000 00 FF' 1000
        $sw = [System.Diagnostics.Stopwatch]::StartNew()
        Send-Text "`r"
        $got = Receive-Until $Prompt 30000
        $ms = $sw.ElapsedMilliseconds
        if (-not $script:timedOut -and $got -match '\*OK') { Pass ('F read 32640 bytes in {0} ms = {1:N1} KB/s' -f $ms, (32640 / 1.024 / $ms)) }
        else { Fail 'F speed' "got '$(Show $got)'" }
    }
} finally {
    $script:sp.Close()
}

if ($script:failed -eq 0) { Write-Host 'ALL GREEN' } else { Write-Host "$($script:failed) check(s) failed" }
exit $script:failed
