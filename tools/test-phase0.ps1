# #######################################################################
# ###                                                                 ###
# ###           test-phase0 - acceptance of phase 0 on the board      ###
# ###                                                                 ###
# #######################################################################
# Drives the board over the console (JP3 via USB serial adapter) and resets
# it through the USBasp. -Baud is the rate the board is set to right now;
# the run leaves the board at that rate again.
#
# Usage: powershell -NoProfile -File tools\test-phase0.ps1 -Port COM4 -Baud 115200
#        [-ExpectUsbId 'VID_1A86&PID_7523']   ('' skips the USB ID check)
#        -SwitchTo <rate>  only switches the stored rate from -Baud to <rate>, no checks
# Exit code: number of failed checks (0 = all green).

param(
    [Parameter(Mandatory = $true)][string]$Port,
    [ValidateSet(9600, 115200)][int]$Baud = 115200,
    [ValidateSet(0, 9600, 115200)][int]$SwitchTo = 0,
    [string]$ExpectUsbId = 'VID_1A86&PID_7523',
    [string]$Avrdude = 'C:\Program Files\avrdude\avrdude.exe'
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'console-lib.ps1')

# === Checks ============================================================

Assert-UsbId
$script:sp = Open-Console $Baud
try {
    Write-Host "Board expected at $Baud baud on $Port"

    if ($SwitchTo -ne 0) {
        if ($SwitchTo -eq $Baud) { Write-Host "Board already at $Baud"; exit 0 }
        if (Switch-Rate "switch to $SwitchTo" $Baud $SwitchTo) { exit 0 } else { exit 1 }
    }

    # 1 - banner
    $ok = Expect-Banner '1 banner' $Baud

    # 2 - no ESC -> monitor after the 2 s window (SRAM test inside it), one typed echo
    # (Check 3, the 4 KB block echo of phase 0, is gone with the echo mode:
    #  the monitor takes bytes one by one, and a burst at 115200 overruns the
    #  64-byte ring by design - that says nothing about the USART.)
    if ($ok) {
        $sw = [System.Diagnostics.Stopwatch]::StartNew()
        $got = Receive-Until $MonitorTitle 6000
        $t = $sw.ElapsedMilliseconds
        if ($script:timedOut) { Fail '2 monitor' "no monitor title, got '$(Show $got)'" }
        elseif ($t -lt 1700 -or $t -gt 4500) { Fail '2 monitor' "came after $t ms, expected ~2300" }
        else {
            $got = Receive-Until $Prompt 3000
            Type-Text 'hello'
            $got = Receive-Until 'hello' 1000
            if ($script:timedOut) { Fail '2 monitor' "no echo, got '$(Show $got)'" }
            else { Pass "2 monitor after the window ($t ms), echo" }
        }
    }

    $other = Other-Rate $Baud
    $current = $Baud

    # 4 - ESC opens the setup: FF first, current rate shown
    $s = Open-Setup '4 setup' $Baud
    if ($null -ne $s) {
        if (-not $s.Contains("$([char]12)Z80M setup")) { Fail '4 setup' "no FF before the menu, got '$(Show $s)'" }
        elseif (-not $s.Contains((Rate-Line $Baud))) { Fail '4 setup' "menu does not show $Baud" }
        else { Pass '4 setup' }
        Send-Text 'Q'
        $null = Receive-Until "Not saved.`r`n" 3000
        Expect-Echo '4 back to echo' 'xyz'
    }

    # 5 - Q discards
    if ($null -ne (Open-Setup '5 quit' $Baud)) {
        $m = Menu-Key '5 quit' '1'
        if ($null -ne $m) {
            if (-not $m.Contains("$([char]12)Z80M setup") -or -not $m.Contains((Rate-Line $other))) { Fail '5 quit' "toggle not shown, got '$(Show $m)'" }
            Send-Text 'Q'
            $got = Receive-Until "Not saved.`r`n" 3000
            if ($script:timedOut) { Fail '5 quit' "no 'Not saved.', got '$(Show $got)'" }
            Expect-Echo '5 echo after quit' 'q5'
            if (Expect-Banner '5 old rate kept after reset' $Baud) { }
        }
    }

    # 6 - S saves, effective only after reset
    if ($null -ne (Open-Setup '6 save' $Baud)) {
        $null = Menu-Key '6 save' '1'
        Send-Text 'S'
        $got = Receive-Until "Saved. Baud rate $other takes effect after reset.`r`n" 3000
        if ($script:timedOut) { Fail '6 save' "no save message, got '$(Show $got)'" }
        else {
            Pass '6 save message'
            Expect-Echo '6 old rate until reset' 'abc'
            Set-Rate $other
            if (Expect-Banner "6 new rate $other after reset" $other) { $current = $other }
        }
    }

    # 8 - EEPROM survives flashing
    if ($current -eq $other) {
        $old = $ErrorActionPreference
        $ErrorActionPreference = 'Continue'
        & powershell -NoProfile -File (Join-Path $PSScriptRoot 'flash.ps1') | Write-Host
        $code = $LASTEXITCODE
        $ErrorActionPreference = $old
        if ($code -ne 0) { Fail '8 flash' "flash.ps1 exit $code" }
        else { $null = Expect-Banner "8 rate $other survives flashing" $other }
    } else { Fail '8 flash' 'skipped, board not at the other rate' }

    # 9 - D loads the factory defaults (start from 115200 so it shows)
    if ($current -ne 115200) {
        if (Switch-Rate '9 prepare 115200' $current 115200) { $current = 115200 }
    }
    $m0 = if ($current -eq 115200) { Open-Setup '9 defaults' 115200 } else { $null }
    if ($null -ne $m0) {
        $m = Menu-Key '9 defaults' 'D'
        $want = (Rate-Line 9600), ((Menu-Item 'Disk medium') + 'SD card'), ((Menu-Item 'Soft serial (JP5)') + 'off')
        foreach ($w in $want) {
            if ($null -ne $m -and -not $m.Contains($w)) { Fail '9 defaults' "D does not show '$w', got '$(Show $m)'" }
        }
        # only the rate is saved: medium and soft serial go back to the board's
        # own (the bench runs on the NOR flash; test 7 restores the rate)
        if ($m0.Contains((Menu-Item 'Disk medium') + 'NOR flash')) { $null = Menu-Key '9 keep medium' '2' }
        if ($m0.Contains((Menu-Item 'Soft serial (JP5)') + 'on')) { $null = Menu-Key '9 keep soft serial' '3' }
        Send-Text 'S'
        $got = Receive-Until "Saved. Baud rate 9600 takes effect after reset.`r`n" 3000
        if ($script:timedOut) { Fail '9 defaults' "no save message, got '$(Show $got)'" }
        Set-Rate 9600
        if (Expect-Banner '9 defaults give 9600' 9600) { $current = 9600 }
    }

    # 7 - restore the starting rate
    if ($current -ne $Baud) {
        if (Switch-Rate "7 restore $Baud" $current $Baud) { $current = $Baud }
    }
    if ($current -eq $Baud) { Pass "7 board left at $Baud" } else { Fail '7 restore' "board left at $current" }
} finally {
    $script:sp.Close()
}

if ($script:failed -eq 0) { Write-Host 'ALL GREEN' } else { Write-Host "$($script:failed) check(s) failed" }
exit $script:failed
