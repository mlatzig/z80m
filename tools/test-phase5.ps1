# #######################################################################
# ###                                                                 ###
# ###           test-phase5 - acceptance of phase 5 on the board      ###
# ###                                                                 ###
# #######################################################################
# CCP extensions: DU: prompt and prefix, DIR names per line and console
# 7/8 bit from the setup, SUBMIT on A: from another drive, DEL = BS, the
# `Bad load' ceiling of CBASE $E300. Needs PIP.COM, STAT.COM, XR.COM and
# XS.COM on A: and an empty D:; B: must hold no STAT.COM in user 3.
# -SubmitFile is DRI's SUBMIT.COM (the byte at file offset $04BB 00; the
# script uploads a copy with it set to 01 = A:). Files it makes are erased
# again; the setup ends at the factory values (4 names, 8 bit). -Baud is
# the rate the board is set to; it is not changed.
#
# Usage: powershell -NoProfile -File tools\test-phase5.ps1 -Port COM4 -Baud 115200
#        -SubmitFile <SUBMIT.COM> [-ExpectUsbId 'VID_1A86&PID_7523']
# Exit code: number of failed checks (0 = all green).

param(
    [Parameter(Mandatory = $true)][string]$Port,
    [ValidateSet(9600, 115200)][int]$Baud = 115200,
    [Parameter(Mandatory = $true)][string]$SubmitFile,
    [string]$ExpectUsbId = 'VID_1A86&PID_7523',
    [string]$Avrdude = 'C:\Program Files\avrdude\avrdude.exe'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'console-lib.ps1')

$DirLine = Menu-Item 'DIR names per line'
$BitsLine = Menu-Item 'Console bits'
$FileCount = 7                # D:F1.TMP .. D:F7.TMP for the DIR columns
$DirChoices = 4               # DIR names per line: 4 5 6 3
$ComRecords = 451             # largest .COM: 451 records end below CBASE $E300
$ComMax = $ComRecords * $X_DATA
$ChrDel = [string][char]127   # DEL
$ChrBs = [string][char]8      # BS, the echo of an erase
$ChrCtrlC = [string][char]3   # ^C, a warm boot at the start of a line
# a .COM that prints '!' and returns: LD E,'!' / LD C,2 / CALL 5 / RET
$Bang = [byte[]](0x1E, 0x21, 0x0E, 0x02, 0xCD, 0x05, 0x00, 0xC9)

# Setup: DIR names per line $names and console bits $bits, save; the boot
# goes on into CP/M. $true when A> came.
function Setup-Ccp([string]$name, [int]$names, [int]$bits) {
    $script:BootKey = ''
    $m = Open-Setup $name $Baud
    if ($null -eq $m) { return $false }
    for ($i = 0; $i -lt $DirChoices -and -not $m.Contains($DirLine + $names); $i++) { $m = Menu-Key $name '4' }
    if ($null -eq $m -or -not $m.Contains($DirLine + $names)) { Fail $name "menu does not show $names names, got '$(Show $m)'"; return $false }
    if (-not $m.Contains($BitsLine + $bits)) { $m = Menu-Key $name '5' }
    if ($null -eq $m -or -not $m.Contains($BitsLine + $bits)) { Fail $name "menu does not show $bits bit, got '$(Show $m)'"; return $false }
    Send-Text 'S'
    $got = Receive-Until (Cpm-Prompt 'A') 20000
    if ($script:timedOut) { Fail $name "no A> after the save, got '$(Show $got)'"; return $false }
    return $true
}

# The listing lines of a DIR output (names with '|' between).
function Dir-Lines([string]$got) {
    return @($got -split "`r`n" | Where-Object { $_ -match '^\S{1,8} +\S{0,3}( |\||$)' -and $_ -notmatch '>' })
}

# DIR D:F*.TMP with $n names per line: line lengths n, n, .., rest; no drive
# in front, no trailing space. $true when right.
function Check-Dir([string]$name, [int]$n) {
    $got = Cpm-Cmd $name 'DIR D:F*.TMP' 'A' 5000
    if ($null -eq $got) { return $false }
    $lines = Dir-Lines $got
    $want = @()
    for ($left = $FileCount; $left -gt 0; $left -= $n) { $want += [Math]::Min($n, $left) }
    $have = @($lines | ForEach-Object { $_.Split('|').Count })
    $bad = @($lines | Where-Object { $_ -match '^[A-P]:' -or $_ -match ' $' })
    if (($have -join ',') -eq ($want -join ',') -and $bad.Count -eq 0) { Pass "$name ($($want -join '+') names per line)"; return $true }
    Fail $name "names per line $($have -join ',') (want $($want -join ',')), got '$(Show $got)'"
    return $false
}

# TYPE D:H.BIN ($80..$FF): $true when the console got $want.
function Type-High([string]$name, [byte[]]$want) {
    $got = Cpm-Cmd $name 'TYPE D:H.BIN' 'A' 5000
    if ($null -eq $got) { return $false }
    $w = $Latin1.GetString($want)
    if ($got.Contains($w)) { return $true }
    Fail $name "bytes not as expected, got '$(Show $got)'"
    return $false
}

$sub = Read-SubmitCom $SubmitFile

Assert-UsbId
$script:sp = Open-Console $Baud
try {
    Write-Host "Board expected at $Baud baud on $Port"

    # setup: factory values, boot
    $up = Setup-Ccp 'setup factory' 4 8

    if ($up) {
        # A - prompt with the user number
        $a = ($null -ne (Cpm-Cmd 'A user 5' 'USER 5' 'A5' 5000))
        $a = ($null -ne (Cpm-Cmd 'A user 12' 'USER 12' 'A12' 5000)) -and $a
        $a = ($null -ne (Cpm-Cmd 'A user 0' 'USER 0' 'A' 5000)) -and $a
        if ($a) { Pass 'A prompt A5>, A12>, A>' }

        # B - DU: prefix
        $b = ($null -ne (Cpm-Cmd 'B move' 'B3:' 'B3' 5000))
        if ($b) {
            $b = ($null -ne (Cpm-Cmd 'B pip' 'A0:PIP B:=A:STAT.COM[G0]' 'B3' 20000))
            $r = Cpm-Cmd 'B stat in B3' 'STAT' 'B3' 10000
            $b = $b -and ($null -ne $r) -and ($r -match 'R/W')
            $b = ($null -ne (Cpm-Cmd 'B back' 'A0:' 'A' 5000)) -and $b
        }
        if ($b) {
            $r1 = Cpm-Cmd 'B prefix run' 'B3:STAT' 'A' 10000
            $r2 = Cpm-Cmd 'B prefix dir' 'DIR B3:' 'A' 5000
            $r3 = Cpm-Cmd 'B user 0 dir' 'DIR B:STAT.COM' 'A' 5000
            $b = ($null -ne $r1 -and $r1 -match 'R/W') -and ($null -ne $r2 -and $r2 -match 'STAT\s+COM') -and ($null -ne $r3 -and $r3 -match '(?i)no file')
            if ($b) { Pass 'B B3: moves for good, A0:PIP from B3, B3:STAT runs and stays at A>, DIR B3: sees it, B: user 0 not' }
            else { Fail 'B prefix' "run '$(Show $r1)', dir '$(Show $r2)', user 0 '$(Show $r3)'" }
        }
        $null = Cpm-Cmd 'B clean' 'ERA B3:STAT.COM' 'A' 5000

        # C - DIR names per line: factory 4, then 3 and 6 from the setup
        $c = $true
        for ($i = 1; $i -le $FileCount; $i++) { $c = ($null -ne (Cpm-Cmd 'C files' "SAVE 0 D:F$i.TMP" 'A' 5000)) -and $c }
        $c = (Check-Dir 'C 4 names (factory)' 4) -and $c
        if (Setup-Ccp 'C setup 3' 3 8) { $c = (Check-Dir 'C 3 names' 3) -and $c } else { $c = $false }
        if (Setup-Ccp 'C setup 6' 6 8) { $c = (Check-Dir 'C 6 names' 6) -and $c } else { $c = $false }
        if (-not (Setup-Ccp 'C setup back' 4 8)) { $up = $false }
    }

    if ($up) {
        # D - SUBMIT started on B: runs both lines, leaves no $$$.SUB
        $subText = $Latin1.GetBytes("DIR D:F1.TMP`r`nERA D:F1.TMP`r`n")
        if ((Put-Data 'D submit.com' $sub 'SUBMIT.COM') -and (Put-Data 'D t.sub' $subText 'B:T.SUB')) {
            $null = Cpm-Cmd 'D to B' 'B:' 'B' 5000
            $got = Cpm-Start 'D submit' 'A:SUBMIT T' 'ERA D:F1.TMP' 15000
            $end = Receive-Until (Cpm-Prompt 'B') 10000
            $null = Cpm-Cmd 'D back' 'A:' 'A' 5000
            $r1 = Cpm-Cmd 'D erased' 'DIR D:F1.TMP' 'A' 5000
            $r2 = Cpm-Cmd 'D sub a' 'DIR A:$$$.SUB' 'A' 5000
            $r3 = Cpm-Cmd 'D sub b' 'DIR B:$$$.SUB' 'A' 5000
            $ran = ($null -ne $got) -and ($got -match 'DIR D:F1\.TMP\s+F1\s+TMP')
            $gone = ($r1 -match '(?i)no file') -and ($r2 -match '(?i)no file') -and ($r3 -match '(?i)no file')
            if ($ran -and $gone -and -not $script:timedOut) { Pass 'D SUBMIT on B: ran both lines, no $$$.SUB left' }
            else { Fail 'D submit' "run '$(Show $got)$(Show $end)', dir '$(Show $r1)' / '$(Show $r2)' / '$(Show $r3)'" }
            $null = Cpm-Cmd 'D clean' 'ERA B:T.SUB' 'A' 5000
            $null = Cpm-Cmd 'D clean' 'ERA A:SUBMIT.COM' 'A' 5000
        }

        # E - DEL erases like BS: 'DIR D:F2.TMPX' DEL runs DIR D:F2.TMP; the
        #     echo is a backspace, not the deleted X again (DRI's rubout echo)
        Type-Text 'DIR D:F2.TMPX'
        $null = Receive-Until 'TMPX' 2000
        Send-Text $ChrDel
        Start-Sleep -Milliseconds 300
        $echo = Receive-Until 'never' 200
        Send-Text "`r"
        $got = Receive-Until (Cpm-Prompt 'A') 5000
        $bs = $echo.Contains($ChrBs) -and -not $echo.Contains('X')
        if (-not $script:timedOut -and $bs -and $got -match 'F2\s+TMP' -and -not $got.Contains('?')) { Pass "E DEL erased the X (echo '$(Show $echo)')" }
        else { Fail 'E del' "echo '$(Show $echo)', got '$(Show $got)'" }

        # F - console 7/8 bit
        $high = [byte[]](128..255)
        $low = [byte[]](0..127)
        if (Put-Data 'F h.bin' $high 'D:H.BIN') {
            if (Type-High 'F 8 bit' $high) { Pass 'F 8 bit: TYPE gives $80-$FF as they are' }
            if (Setup-Ccp 'F setup 7' 4 7) {
                if (Type-High 'F 7 bit' $low) { Pass 'F 7 bit: TYPE gives bit 7 cleared' }
                $null = Round-Trip 'F XR/XS over the console in 7-bit mode' (Binary-Data 1024)
                $null = Setup-Ccp 'F setup 8' 4 8
            }
            $null = Cpm-Cmd 'F clean' 'ERA D:H.BIN' 'A' 5000
        }

        # G - the `Bad load' ceiling
        $com = New-Object byte[] $ComMax
        [Array]::Copy($Bang, $com, $Bang.Length)
        if (Put-Data 'G max' $com 'D:BIG.COM') {
            $r = Cpm-Cmd 'G max run' 'D:BIG' 'A' 10000
            if ($null -ne $r -and $r.Contains('!') -and -not $r.Contains('Bad load')) { Pass "G a .COM of $ComMax B loads and runs" }
            else { Fail 'G max' "got '$(Show $r)'" }
        }
        $com = New-Object byte[] ($ComMax + $X_DATA)
        [Array]::Copy($Bang, $com, $Bang.Length)
        if (Put-Data 'G over' $com 'D:BIG.COM') {
            $r = Cpm-Cmd 'G over run' 'D:BIG' 'A' 10000
            if ($null -ne $r -and $r.Contains('Bad load')) { Pass "G one record more ($($ComMax + $X_DATA) B): Bad load" }
            else { Fail 'G over' "got '$(Show $r)'" }
        }
        $null = Cpm-Cmd 'G clean' 'ERA D:BIG.COM' 'A' 5000

        # H - the prefix's area does not leak: ^C at ERA's
        #     question, a syntax error in a submit, bad DU: forms
        $got = Cpm-Start 'H era' 'ERA B3:*.*' '(y/n)?' 5000
        if ($null -ne $got) {
            Send-Text $ChrCtrlC
            $got = Receive-Until (Cpm-Prompt 'A') 10000
            if (-not $script:timedOut) { Pass 'H ^C at ERA B3:*.* - back at A>, not A3>' }
            else { Fail 'H era' "got '$(Show $got)'" }
        }
        $subBad = $Latin1.GetBytes("TYPE B3:*.*`r`nDIR D:F2.TMP`r`n")
        if ((Put-Data 'H submit.com' $sub 'SUBMIT.COM') -and (Put-Data 'H bad.sub' $subBad 'BAD.SUB')) {
            $got = Cpm-Start 'H submit' 'SUBMIT BAD' 'TYPE B3:*.*' 15000
            $end = Receive-Until (Cpm-Prompt 'A') 10000
            $r = Cpm-Cmd 'H sub left' 'DIR A:$$$.SUB' 'A' 5000
            if ($null -ne $got -and $end.Contains('?') -and -not $end.Contains('DIR D:F2') -and $r -match '(?i)no file') { Pass 'H syntax error with a prefix in a submit: job ends, no $$$.SUB left' }
            else { Fail 'H submit' "run '$(Show $got)$(Show $end)', dir '$(Show $r)'" }
            $null = Cpm-Cmd 'H clean' 'ERA BAD.SUB' 'A' 5000
            $null = Cpm-Cmd 'H clean' 'ERA SUBMIT.COM' 'A' 5000
        }
        $h = $true
        foreach ($bad in @('A16:', 'A20:', 'A256:', 'B271:')) {
            $r = Cpm-Cmd 'H bad du' $bad 'A' 5000
            if ($null -eq $r -or -not $r.Contains("$bad?")) { Fail 'H bad du' "'$bad' got '$(Show $r)'"; $h = $false }
        }
        if ($h) { Pass 'H A16:, A20:, A256:, B271: are syntax errors, the prompt stays A>' }
        # a letter and digits without a colon are a file name (phase 7a fix:
        # the parser gave H20.TMP? because 20 is no user area)
        $h = $true
        foreach ($name in @('H20.TMP', 'A100.COM', 'B271X.TMP')) {
            $r = Cpm-Cmd 'H name' "SAVE 0 $name" 'A' 5000
            if ($null -eq $r -or $r.Contains('?')) { Fail 'H name' "'SAVE 0 $name' got '$(Show $r)'"; $h = $false }
        }
        $r = Cpm-Cmd 'H name dir' 'DIR' 'A' 5000
        if ($h -and $null -ne $r -and $r.Contains('H20      TMP') -and $r.Contains('A100     COM') -and $r.Contains('B271X    TMP')) { Pass 'H H20.TMP, A100.COM, B271X.TMP are file names (SAVE, DIR)' }
        elseif ($h) { Fail 'H name dir' "got '$(Show $r)'" }
        foreach ($name in @('H20.TMP', 'A100.COM', 'B271X.TMP')) { $null = Cpm-Cmd 'H clean' "ERA $name" 'A' 5000 }
        $null = Cpm-Cmd 'clean' 'ERA D:F*.TMP' 'A' 5000
    }
} finally {
    $script:sp.Close()
}

if ($script:failed -eq 0) { Write-Host 'ALL GREEN' } else { Write-Host "$($script:failed) check(s) failed" }
exit $script:failed
