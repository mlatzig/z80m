# #######################################################################
# ###                                                                 ###
# ###           test-phase6 - acceptance of phase 6 on the board      ###
# ###                                                                 ###
# #######################################################################
# Properties: set and shown on the setup page 6 (31 slots in the EEPROM),
# %NAME expanded by the CCP, the program search along PATH. Needs STAT.COM
# on A: (user 0) and none in B3, an empty D:. -SubmitFile is DRI's
# SUBMIT.COM (patched on the upload copy as in phase 5). The script
# deletes every property at the start and at the end; the config is not
# changed (the setup is left with Q). -Baud is the rate the board is set to.
# The checks are named after the rows of the spec (section 8.2); they run
# in the order the setup visits need: A, then C and B on the next reset,
# D-G in CP/M, the rest of F with two more setup visits.
#
# Usage: powershell -NoProfile -File tools\test-phase6.ps1 -Port COM4 -Baud 115200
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

$SlotCount = 31               # property slots in the EEPROM
$ValueMax = 24                # characters of a value
$CountLine = Menu-Item 'Properties'   # the menu line of page 6, then "n of 31"
$ChrBs = [string][char]8      # BS, erases on the page
$TypeText = "PHASE6 TYPE OK`r`n"
$Long = 'L' * $ValueMax       # a value of 24 characters

# A refusal: the line gives $msg and the store stays as it was.
function Expect-Refused([string]$name, [string]$line, [string]$msg) {
    $p = Props-Line $name $line
    if ($null -eq $p) { return $false }
    if ($p.Contains($msg)) { return $true }
    Fail $name "'$line' did not give '$msg', got '$(Show $p)'"
    return $false
}

$sub = Read-SubmitCom $SubmitFile

Assert-UsbId
$script:sp = Open-Console $Baud
try {
    Write-Host "Board expected at $Baud baud on $Port"

    # A - set, list, overwrite, delete, refusals, the count on the menu
    $p = Open-Props 'A page'
    if ($null -ne $p) { $p = Props-Clear 'A clear' $p }
    if ($null -ne $p) {
        $a = $true
        foreach ($l in @('ED=WS', 'low=Mixed Case', 'X=1', 'ED=VDE', 'X=')) {
            $p = Props-Line 'A set' $l
            if ($null -eq $p) { $a = $false; break }
        }
        $e = @(Page-Entries $p)
        $want = @('ED=VDE', 'LOW=Mixed Case')
        if ($a -and (($e | Sort-Object) -join '|') -eq ($want -join '|')) { Pass "A set, key upper-cased, value case kept, overwrite, delete: $($e -join ', ')" }
        else { Fail 'A set' "page shows '$($e -join ', ')', want '$($want -join ', ')'" }
        $r = (Expect-Refused 'A long' ('V=' + 'X' * ($ValueMax + 1)) 'longer than 24')
        $r = (Expect-Refused 'A key' 'A-B=1' 'Bad name') -and $r
        $r = (Expect-Refused 'A key 9' 'NINECHARS=1' 'Bad name') -and $r
        $r = (Expect-Refused 'A eq' 'NOEQUAL' "No '='") -and $r
        $r = (Expect-Refused 'A missing' 'NOPE=' 'Not found') -and $r
        $p = Props-Line 'A after' 'ED=VDE'
        if ($r -and $null -ne $p -and (@(Page-Entries $p).Count -eq 2)) { Pass 'A refused: 25 characters, bad name, 9 characters, no =, Not found - store unchanged' }
        elseif ($r) { Fail 'A refused' "store changed, page '$(Show $p)'" }
        # BS over a second '=': the value stays as typed
        Type-Text 'BS=a='
        $null = Receive-Until 'BS=a=' 2000
        Send-Text $ChrBs
        Type-Text 'x'
        Send-Text "`r"
        $p = Receive-Until $PageEnd $MsgMs
        if (-not $script:timedOut -and @(Page-Entries $p) -contains 'BS=ax') { Pass 'A BS over a second = keeps the value as typed (BS=ax)' }
        else { Fail 'A bs' "page '$(Show $p)'" }
        $p = Props-Line 'A bs clean' 'BS='
        $m = Leave-Props 'A leave'
        if ($null -ne $m -and $m.Contains("${CountLine}2 of $SlotCount")) { Pass "A menu shows 2 of $SlotCount" }
        elseif ($null -ne $m) { Fail 'A count' "menu '$(Show $m)'" }
    }

    # C - kept over a reset; B - 31 fill the store, the 32nd is refused
    $p = Open-Props 'C page'
    if ($null -ne $p) {
        $e = @(Page-Entries $p)
        if ((($e | Sort-Object) -join '|') -eq 'ED=VDE|LOW=Mixed Case') { Pass 'C properties kept over a reset' }
        else { Fail 'C kept' "page shows '$($e -join ', ')'" }
        $p = Props-Clear 'B clear' $p
        $b = ($null -ne $p)
        for ($i = 1; $b -and $i -le $SlotCount; $i++) {
            $p = Props-Line 'B fill' "K$i=$i"
            $b = ($null -ne $p)
        }
        if ($b) {
            $n = @(Page-Entries $p).Count
            $full = Expect-Refused 'B full' 'K32=32' 'Store full'
            $p = Props-Line 'B overwrite' 'K5=FIVE'
            if ($n -eq $SlotCount -and $full -and $null -ne $p -and $p.Contains('K5=FIVE')) { Pass "B $SlotCount keys fill the store, the 32nd is refused, a key still changes" }
            elseif ($full) { Fail 'B fill' "$n entries, page '$(Show $p)'" }
        }
        if ($null -ne $p) { $p = Props-Clear 'B clear' $p }
        if ($null -ne $p) {
            foreach ($l in @('F=D:T.TXT', "L=$Long", 'Q=%F', 'PATH=B5,A0')) {
                $p = Props-Line 'D set' $l
                if ($null -eq $p) { break }
            }
        }
        $up = ($null -ne $p) -and ($null -ne (Leave-Props 'D leave'))
    } else { $up = $false }

    if ($up) {
        # D - expansion: a value, %%, an unknown name, in a submit line
        if (Put-Data 'D t.txt' ($Latin1.GetBytes($TypeText)) 'D:T.TXT') {
            $r = Cpm-Cmd 'D type' 'TYPE %F' 'A' 5000
            if ($null -ne $r -and $r.Contains('PHASE6 TYPE OK')) { Pass 'D TYPE %F types D:T.TXT' } elseif ($null -ne $r) { Fail 'D type' "got '$(Show $r)'" }
            $r1 = Cpm-Cmd 'D double' '%%Q' 'A' 5000
            $r2 = Cpm-Cmd 'D unknown' '%NOPE' 'A' 5000
            $r3 = Cpm-Cmd 'D no pass' '%Q' 'A' 5000
            # Q=%F: expanded once gives %F?, a second pass would give D:T.TXT?
            if ($null -ne $r1 -and $r1.Contains('%Q?') -and -not $r1.Contains('%%') -and $null -ne $r2 -and $r2.Contains('%NOPE?') -and $null -ne $r3 -and $r3.Contains('%F?')) {
                Pass 'D %% gives %, an unknown name stays, a value is expanded once (%Q -> %F)'
            } else { Fail 'D rules' "'%%Q' '$(Show $r1)', '%NOPE' '$(Show $r2)', '%Q' '$(Show $r3)'" }
            $subText = $Latin1.GetBytes("TYPE %F`r`n")
            if ((Put-Data 'D submit.com' $sub 'SUBMIT.COM') -and (Put-Data 'D e.sub' $subText 'E.SUB')) {
                $got = Cpm-Start 'D submit' 'SUBMIT E' 'TYPE %F' 15000
                $end = Receive-Until (Cpm-Prompt 'A') 10000
                if ($null -ne $got -and $end.Contains('PHASE6 TYPE OK')) { Pass 'D expansion in a submit line' }
                else { Fail 'D submit' "got '$(Show $got)$(Show $end)'" }
                $null = Cpm-Cmd 'D clean' 'ERA E.SUB' 'A' 5000
                $null = Cpm-Cmd 'D clean' 'ERA SUBMIT.COM' 'A' 5000
            }

            # E - a line expanded past 127 characters runs nothing
            $r = Cpm-Cmd 'E long' 'TYPE %L%L%L%L%L%L' 'A' 5000
            if ($null -ne $r -and $r.Contains('Too long') -and -not $r.Contains('?')) { Pass 'E 5 + 6 x 24 characters: Too long, nothing runs' }
            elseif ($null -ne $r) { Fail 'E long' "got '$(Show $r)'" }
        }

        # F, G - PATH: found from B3 on A0, the prompt stays B3>; a typed
        #        prefix does not search
        $null = Cpm-Cmd 'F to B3' 'B3:' 'B3' 5000
        $r1 = Cpm-Cmd 'F path' 'STAT' 'B3' 10000
        $r2 = Cpm-Cmd 'F prefix' 'B3:STAT' 'B3' 5000
        if ($null -ne $r1 -and $r1 -match 'R/W' -and $null -ne $r2 -and $r2.Contains('STAT?')) { Pass 'F, G STAT from B3 found on A0 (PATH=B5,A0), back at B3>; B3:STAT does not search' }
        else { Fail 'F path' "STAT '$(Show $r1)', B3:STAT '$(Show $r2)'" }
        $null = Cpm-Cmd 'F back' 'A0:' 'A' 5000
    }

    # F - entries without a disk (E:, the BIOS has A-D) and malformed ones
    #     are skipped: a miss must not end in a select error;
    #     skipping the current DU is checked on the host only (a second open
    #     of B3 would fail the same way)
    $p = Open-Props 'F page'
    if ($null -ne $p) { $p = Props-Line 'F set' 'PATH=E0,B3,Q1,A0' }
    if ($null -ne $p -and $null -ne (Leave-Props 'F leave')) {
        $null = Cpm-Cmd 'F to B3' 'B3:' 'B3' 5000
        $r = Cpm-Cmd 'F skip' 'STAT' 'B3' 10000
        $r2 = Cpm-Cmd 'F miss' 'NOSUCH' 'B3' 10000
        if ($null -ne $r -and $r -match 'R/W' -and $null -ne $r2 -and $r2.Contains('NOSUCH?') -and -not $r2.Contains('Bdos Err')) {
            Pass 'F PATH=E0,B3,Q1,A0 from B3: STAT found on A0; a miss gives NOSUCH?, no select error on E:'
        } else { Fail 'F skip' "STAT '$(Show $r)', miss '$(Show $r2)'" }
        $null = Cpm-Cmd 'F back' 'A0:' 'A' 5000
    }
    $p = Open-Props 'end page'
    if ($null -ne $p) { $p = Props-Clear 'end clear' $p }
    if ($null -ne $p -and $null -ne (Leave-Props 'end leave')) {
        $null = Cpm-Cmd 'F to B3' 'B3:' 'B3' 5000
        $r = Cpm-Cmd 'F none' 'STAT' 'B3' 5000
        if ($null -ne $r -and $r.Contains('STAT?')) { Pass 'F without PATH: STAT? from B3' } elseif ($null -ne $r) { Fail 'F none' "got '$(Show $r)'" }
        $null = Cpm-Cmd 'F back' 'A0:' 'A' 5000
        $null = Cpm-Cmd 'clean' 'ERA D:T.TXT' 'A' 5000
    }
} finally {
    $script:sp.Close()
}

if ($script:failed -eq 0) { Write-Host 'ALL GREEN' } else { Write-Host "$($script:failed) check(s) failed" }
exit $script:failed
