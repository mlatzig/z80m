# #######################################################################
# ###                                                                 ###
# ###          test-phase7a - acceptance of phase 7a on the board     ###
# ###                                                                 ###
# #######################################################################
# LS: sorted listing with sizes and attributes, its own DU: argument, the
# pager from ROWS and the width from COLS (30-50). Needs STAT.COM on A:
# (user 0); B3 and B4 are emptied at the start and the end (their files
# are lost).
# The script deletes every property at the start and at the end; the
# config is not changed (the setup is left with Q). -LsFile is the LS.COM
# to put on A: (default z80\build\ls.com). -Baud is the rate the board is
# set to. The checks are named after the rows of the spec (section 6.2);
# E and F share one setup visit (ROWS=6 and COLS=40 at once). B: user 0
# gets ZULU.TMP for check C, erased at the end.
#
# Usage: powershell -NoProfile -File tools\test-phase7a.ps1 -Port COM4 -Baud 115200
#        [-LsFile <LS.COM>] [-ExpectUsbId 'VID_1A86&PID_7523']
# Exit code: number of failed checks (0 = all green).

param(
    [Parameter(Mandatory = $true)][string]$Port,
    [ValidateSet(9600, 115200)][int]$Baud = 115200,
    [string]$LsFile = '',
    [string]$ExpectUsbId = 'VID_1A86&PID_7523',
    [string]$Avrdude = 'C:\Program Files\avrdude\avrdude.exe'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'console-lib.ps1')
if (-not $LsFile) { $LsFile = Join-Path (Split-Path -Parent $PSScriptRoot) 'z80\build\ls.com' }

$More = '-- more --'               # the pager's prompt
$ChrCtrlC = [string][char]3
$ChrCtrlS = [string][char]19
$Bad = 'LS: bad argument'
# the files of B3, made in this order (not sorted) by SAVE <pages> <name>
$Files = @(@('ECHO.DAT', 130), @('CHARLIE.TXT', 1), @('ALPHA.TXT', 3), @('BRAVO.COM', 9), @('DELTA.TXT', 1), @('FOXTROT.TXT', 1))
# the listing at the 30-character width, sorted: SAVE n writes 2n records
$Want30 = @(
    'ALPHA   .TXT    1K R/O',
    'BRAVO   .COM    3K     SYS',
    'CHARLIE .TXT    1K',
    'DELTA   .TXT    1K',
    'ECHO    .DAT   33K',
    'FOXTROT .TXT    1K')
$Sum = 'B3: 6 files, 40K'
$H_Files = 40                  # empty files on B4 for check H
$H_Sum = "B4: $H_Files files, 0K"

# The entry lines of an LS output (NAME    .TYP ...); the pager's erase
# (CR, blanks, CR) in front of the first line of a page is dropped.
function Ls-Lines([string]$out) {
    return @($out -split "`r`n" | ForEach-Object { $_ -replace "^.*`r", '' } | Where-Object { $_ -cmatch '^[A-Z0-9 ]{8}\.[A-Z0-9 ]{3} ' })
}

# The column (1-based) where $word ends in the line of $name, 0 if not there.
function End-Col([string[]]$lines, [string]$name, [string]$word) {
    foreach ($l in $lines) {
        if ($l.StartsWith($name)) {
            $i = $l.IndexOf($word)
            if ($i -ge 0) { return $i + $word.Length }
        }
    }
    return 0
}

# Opens the properties page, deletes all, sets $lines, leaves into CP/M.
# Returns $true at A>.
function Set-Props([string]$name, [string[]]$lines) {
    $p = Open-Props "$name page"
    if ($null -ne $p) { $p = Props-Clear "$name clear" $p }
    foreach ($l in $lines) {
        if ($null -eq $p) { break }
        $p = Props-Line "$name set" $l
    }
    return ($null -ne $p) -and ($null -ne (Leave-Props "$name leave"))
}

# Empties a DU (R/O and SYS cleared first, else ERA refuses), back at A>.
function Clear-Area([string]$name, [string]$du) {
    $null = Cpm-Cmd $name "${du}:" $du 5000
    $null = Cpm-Cmd $name 'A0:STAT *.* $R/W' $du 15000
    $null = Cpm-Cmd $name 'A0:STAT *.* $DIR' $du 15000
    $got = Cpm-Start $name 'ERA *.*' '(y/n)?' 5000
    if ($null -ne $got) {
        Type-Text 'Y'
        Send-Text "`r"
        $null = Receive-Until (Cpm-Prompt $du) 10000
    }
    $null = Cpm-Cmd $name 'A0:' 'A' 5000
}

# LS B3: with the pager: page 1 up to the prompt, a key, the rest. Returns
# @(page1, rest) or $null.
function Ls-Paged([string]$name, [string]$key) {
    $p1 = Cpm-Start $name 'LS B3:' $More 15000
    if ($null -eq $p1) { return $null }
    Start-Sleep -Milliseconds 200      # the key after the prompt, not into it
    Send-Text $key
    $rest = Receive-Until (Cpm-Prompt 'A') 15000
    if ($script:timedOut) { Fail $name "no A> after the key, got '$(Show $rest)'"; return $null }
    return @($p1, $rest)
}

$ls = [System.IO.File]::ReadAllBytes($LsFile)

Assert-UsbId
$script:sp = Open-Console $Baud
try {
    Write-Host "Board expected at $Baud baud on $Port, LS.COM $($ls.Length) B"

    # setup - no properties, LS.COM on A:, B3 empty
    $up = Set-Props 'setup' @()
    if ($up) { $up = Put-Data 'setup ls.com' $ls 'LS.COM' }
    if ($up) {
        Clear-Area 'setup b3' 'B3'
        Clear-Area 'setup b4' 'B4'

        # A - an empty directory still has its sum line
        $r = Cpm-Cmd 'A empty' 'LS B3:' 'A' 10000
        if ($null -ne $r -and $r.Contains('B3: 0 files, 0K') -and (Ls-Lines $r).Count -eq 0) { Pass 'A LS B3: on an empty B3 gives B3: 0 files, 0K' }
        elseif ($null -ne $r) { Fail 'A empty' "got '$(Show $r)'" }

        # B - sorted, sizes, attributes in their slots, the sum line; the
        #     SYS file is listed, DIR does not show it
        $null = Cpm-Cmd 'B to B3' 'B3:' 'B3' 5000
        foreach ($f in $Files) { $null = Cpm-Cmd 'B save' "SAVE $($f[1]) $($f[0])" 'B3' 15000 }
        $null = Cpm-Cmd 'B r/o' 'A0:STAT ALPHA.TXT $R/O' 'B3' 15000
        $null = Cpm-Cmd 'B sys' 'A0:STAT BRAVO.COM $SYS' 'B3' 15000
        $null = Cpm-Cmd 'B back' 'A0:' 'A' 5000
        $r = Cpm-Cmd 'B list' 'LS B3:' 'A' 15000
        $d = Cpm-Cmd 'B dir' 'DIR B3:' 'A' 10000
        if ($null -ne $r) {
            $l = Ls-Lines $r
            if (($l -join '|') -eq ($Want30 -join '|') -and $r.Contains($Sum)) { Pass "B LS B3: sorted, sizes 1K/3K/1K/1K/33K/1K, R/O and SYS in their slots, '$Sum'" }
            else { Fail 'B list' "got '$($l -join '|')', want '$($Want30 -join '|')' and '$Sum'; all '$(Show $r)'" }
        }
        if ($null -ne $d) {
            if ($d.Contains('ALPHA') -and -not $d.Contains('BRAVO')) { Pass 'B DIR B3: does not show the SYS file BRAVO.COM, LS does' }
            else { Fail 'B dir' "got '$(Show $d)'" }
        }

        # C - LS B: lists user 0 of B: (ZULU.TMP), not B3 and not A:; the
        #     caller's user after LS B3: is not visible here (the crt ends
        #     with a warm boot, which takes the user from location 4)
        $null = Cpm-Cmd 'C zulu' 'SAVE 1 B:ZULU.TMP' 'A' 10000
        $r = Cpm-Cmd 'C b0' 'LS B:' 'A' 10000
        if ($null -ne $r -and $r.Contains('ZULU    .TMP    1K') -and -not $r.Contains('ALPHA') -and -not $r.Contains('LS      .COM') -and $r -match "`r`nB: \d+ files?, \d+K") { Pass 'C LS B: lists user 0 of B: (ZULU.TMP), not B3, not A:' }
        elseif ($null -ne $r) { Fail 'C b0' "got '$(Show $r)'" }

        # D - a pattern; bad arguments
        $r = Cpm-Cmd 'D pattern' 'LS B3:*.TXT' 'A' 10000
        $e = Cpm-Cmd 'D e' 'LS E:' 'A' 5000
        $u = Cpm-Cmd 'D b16' 'LS B16:' 'A' 5000
        if ($null -ne $r) {
            $l = Ls-Lines $r
            $want = @($Want30 | Where-Object { $_.Contains('.TXT') })
            if (($l -join '|') -eq ($want -join '|') -and $r.Contains('B3: 4 files, 4K')) { Pass 'D LS B3:*.TXT lists the 4 .TXT files' }
            else { Fail 'D pattern' "got '$(Show $r)'" }
        }
        if ($null -ne $e -and $null -ne $u) {
            # B16: never reaches LS: the CCP refuses it as at the prompt
            # (phase 5); LS's own refusal is a host test
            if ($e.Contains($Bad) -and -not $e.Contains('Bdos Err') -and $u.Contains('B16:?')) { Pass "D LS E: gives '$Bad', LS B16: the CCP's B16:?" }
            else { Fail 'D bad' "E: '$(Show $e)', B16: '$(Show $u)'" }
        }
    }

    # E - ROWS=6: 4 entries a page; F - COLS=40: the slots end at 40
    if ($up -and (Set-Props 'E' @('ROWS=6', 'COLS=40'))) {
        $r = Ls-Paged 'E page' ' '
        if ($null -ne $r) {
            $l1 = Ls-Lines $r[0]
            $l2 = Ls-Lines $r[1]
            if ($l1.Count -eq 4 -and $l2.Count -eq 2 -and $r[1].Contains($Sum) -and -not $r[1].Contains($More)) { Pass 'E ROWS=6: 4 entries, -- more --, a key gives the last 2 and the sum line' }
            else { Fail 'E page' "page 1 '$($l1 -join '|')', rest '$(Show $r[1])'" }
            $ro = End-Col $l1 'ALPHA' 'R/O'
            $sys = End-Col $l1 'BRAVO' 'SYS'
            $max = ($l1 + $l2 | ForEach-Object { $_.Length } | Measure-Object -Maximum).Maximum
            if ($ro -eq 32 -and $sys -eq 36 -and $max -le 40) { Pass 'F COLS=40: R/O ends at column 32, SYS at 36, no line over 40' }
            else { Fail 'F cols 40' "R/O at $ro, SYS at $sys, longest $max" }
        }
        $r = Ls-Paged 'E ctrl-c' $ChrCtrlC
        if ($null -ne $r) {
            if ((Ls-Lines $r[1]).Count -eq 0 -and $r[1].Contains($Sum)) { Pass 'E ^C at -- more -- ends the list with the sum line, A> back' }
            else { Fail 'E ctrl-c' "rest '$(Show $r[1])'" }
        }
    }

    # F - COLS=80 is capped at 50; COLS=X and COLS=20 give the 30 characters
    foreach ($c in @(@('80', 42, 46, 50), @('X', 22, 26, 30), @('20', 22, 26, 30))) {
        if (-not $up -or -not (Set-Props "F $($c[0])" @("COLS=$($c[0])"))) { continue }
        $r = Cpm-Cmd "F cols $($c[0])" 'LS B3:' 'A' 15000
        if ($null -eq $r) { continue }
        $l = Ls-Lines $r
        $ro = End-Col $l 'ALPHA' 'R/O'
        $sys = End-Col $l 'BRAVO' 'SYS'
        $max = ($l | ForEach-Object { $_.Length } | Measure-Object -Maximum).Maximum
        if ($l.Count -eq 6 -and $ro -eq $c[1] -and $sys -eq $c[2] -and $max -le $c[3] -and -not $r.Contains($More)) { Pass "F COLS=$($c[0]): R/O ends at column $($c[1]), SYS at $($c[2]), no line over $($c[3])" }
        else { Fail "F cols $($c[0])" "$($l.Count) lines, R/O at $ro, SYS at $sys, longest $max" }
    }

    # G - no properties: the 30-character lines, no pager
    if ($up -and (Set-Props 'G' @())) {
        $r = Cpm-Cmd 'G none' 'LS B3:' 'A' 15000
        if ($null -ne $r) {
            $l = Ls-Lines $r
            if (($l -join '|') -eq ($Want30 -join '|') -and -not $r.Contains($More)) { Pass 'G no properties: the 30-character lines, no pager' }
            else { Fail 'G none' "got '$(Show $r)'" }
        }

        # H - without a pager LS reads ^S and ^C itself (DRI's
        #     BDOS 2 buffers other keys and then stops looking). The key goes
        #     after the first line, while LS lists 40 empty files of B4 (about
        #     100 ms of output): a key typed before LS runs is taken by the
        #     CCP's CRLF just before it starts the program (UNKWN8), so it
        #     says nothing about LS.
        $null = Cpm-Cmd 'H to B4' 'B4:' 'B4' 5000
        for ($i = 1; $i -le $H_Files; $i++) { $null = Cpm-Cmd 'H save' ('SAVE 0 H{0:D2}.TMP' -f $i) 'B4' 5000 }
        $null = Cpm-Cmd 'H back' 'A0:' 'A' 5000
        $null = Cpm-Start 'H ctrl-s' 'LS B4:' "`r`nH01     .TMP" 10000
        Send-Text $ChrCtrlS
        $held = Receive-Until $H_Sum 1000
        $wasHeld = $script:timedOut
        Send-Text ' '
        $rest = Receive-Until (Cpm-Prompt 'A') 10000
        $n1 = (Ls-Lines $held).Count
        $n = 1 + (Ls-Lines ($held + $rest)).Count
        if ($wasHeld -and $n1 -lt ($H_Files - 1) -and $n -eq $H_Files -and $rest.Contains($H_Sum)) { Pass "H no pager: ^S after the first line holds ($n1 more in flight), a key lists all $H_Files" }
        else { Fail 'H ctrl-s' "held $wasHeld, $n1 lines before the key, $n in all, rest '$(Show $rest)'" }
        $null = Cpm-Start 'H ctrl-c' 'LS B4:' "`r`nH01     .TMP" 10000
        Send-Text $ChrCtrlC
        $r = Receive-Until (Cpm-Prompt 'A') 10000
        $n = 1 + (Ls-Lines $r).Count
        if (-not $script:timedOut -and $n -lt $H_Files -and $r.Contains($H_Sum)) { Pass "H no pager: ^C after the first line ends the list ($n of $H_Files shown), the sum line follows" }
        else { Fail 'H ctrl-c' "$n lines, got '$(Show $r)'" }
        Clear-Area 'end b4' 'B4'

        Clear-Area 'end b3' 'B3'
        $null = Cpm-Cmd 'end zulu' 'ERA B:ZULU.TMP' 'A' 5000
        $null = Cpm-Cmd 'end ls' 'ERA LS.COM' 'A' 5000
    }
} finally {
    $script:sp.Close()
}

if ($script:failed -eq 0) { Write-Host 'ALL GREEN' } else { Write-Host "$($script:failed) check(s) failed" }
exit $script:failed
