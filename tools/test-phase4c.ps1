# #######################################################################
# ###                                                                 ###
# ###          test-phase4c - acceptance of phase 4c on the board     ###
# ###                                                                 ###
# #######################################################################
# Soft serial on JP5 (9600 baud) as UR1:/UP1:. Needs a second serial
# adapter on JP5 (its RXD on JP5.2, its TXD on JP5.3, GND) at -Port2, XR.COM
# and XS.COM on A: (phase 4a) and an empty D:. Switches the soft serial on
# in the setup, checks it raw through the monitor and with XR/XS, then
# switches it off again (the factory state) and checks that too. -Baud is
# the console rate; it is not changed.
#
# Usage: powershell -NoProfile -File tools\test-phase4c.ps1 -Port COM4 -Port2 COM8 -Baud 115200
#        [-ExpectUsbId 'VID_1A86&PID_7523']   ('' skips the USB ID check; both ports)
# Exit code: number of failed checks (0 = all green).

param(
    [Parameter(Mandatory = $true)][string]$Port,
    [Parameter(Mandatory = $true)][string]$Port2,
    [ValidateSet(9600, 115200)][int]$Baud = 115200,
    [string]$ExpectUsbId = 'VID_1A86&PID_7523',
    [string]$Avrdude = 'C:\Program Files\avrdude\avrdude.exe'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'console-lib.ps1')

$SerBaud = 9600               # the soft serial rate (fixed in the firmware)
$SerLine = Menu-Item 'Soft serial (JP5)'
$BurstSize = 128              # one burst into the ring (SER_RING_SIZE)
$ReadBytes = 255 * 128        # the monitor L of 255 sectors (as test-phase3 F)

# Setup: soft serial to $want ('on'/'off') with 3, optionally I (install
# XR/XS of this firmware), save. $true or $null.
function Setup-Serial([string]$name, [string]$want, [bool]$install = $false) {
    $script:BootKey = ''
    $m = Open-Setup $name $Baud
    if ($null -eq $m) { return $null }
    if (-not $m.Contains($SerLine + $want)) { $m = Menu-Key $name '3' }
    if ($null -eq $m -or -not $m.Contains($SerLine + $want)) { Fail $name "menu does not show '$want', got '$(Show $m)'"; return $null }
    if ($install) { $m = Menu-Key $name 'I' }
    Send-Text 'S'
    $got = Receive-Until 'takes effect after reset.' 3000
    if ($script:timedOut) { Fail $name "no save message, got '$(Show $got)'"; return $null }
    return $true
}

# Runs $code with the XMODEM functions on the second port (console carry kept).
function On-Port2([scriptblock]$code) {
    $sp1 = $script:sp
    $carry1 = $script:carry
    $script:sp = $script:sp2
    $script:carry = ''
    try { return (& $code) } finally { $script:sp = $sp1; $script:carry = $carry1 }
}

# Reset into the monitor.
function Monitor-Boot([string]$name) {
    $script:BootKey = 'M'
    return ((Expect-Banner "$name banner" $Baud) -and (Expect-Monitor "$name monitor" 8000))
}

# Reset into CP/M, A>.
function Cpm-Boot([string]$name) {
    $script:BootKey = ''
    if (-not (Expect-Banner "$name banner" $Baud)) { return $false }
    $got = Receive-Until (Cpm-Prompt 'A') 15000
    if ($script:timedOut) { Fail $name "no A>, got '$(Show $got)'"; return $false }
    return $true
}

# Monitor L of 255 sectors: KB/s or -1.
function Read-Speed([string]$name) {
    Type-Text 'L 1000 0000 00 FF'
    $null = Receive-Until 'L 1000 0000 00 FF' 1000
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    Send-Text "`r"
    $got = Receive-Until $Prompt 30000
    $ms = $sw.ElapsedMilliseconds
    if ($script:timedOut -or -not ($got -match '\*OK')) { Fail $name "got '$(Show $got)'"; return -1 }
    return [Math]::Round($ReadBytes / 1.024 / $ms, 1)
}

# $data -> XR D:T.BIN over the soft serial -> XS back. $true if exact.
function Soft-Round-Trip([string]$name, [byte[]]$data, [int]$badBlock = 0) {
    if ($null -eq (Cpm-Start $name 'XR D:T.BIN' $GoXr 5000)) { return $false }
    $s = On-Port2 { Xmodem-Send $data $badBlock }
    $got = Receive-Until (Cpm-Prompt 'A') 15000
    if ($s.Result -ne 'ok' -or -not $got.Contains('Received T.BIN')) { Fail $name "send: $($s.Result), console '$(Show $got)'"; return $false }
    $dots = ([regex]::Matches($got, '\.')).Count
    if ($null -eq (Cpm-Start $name 'XS D:T.BIN' $GoXs 5000)) { return $false }
    $r = On-Port2 { Xmodem-Receive }
    $got = Receive-Until (Cpm-Prompt 'A') 15000
    if ($r.Result -ne 'ok' -or -not $got.Contains('Sent T.BIN')) { Fail $name "receive: $($r.Result), console '$(Show $got)'"; return $false }
    $null = Cpm-Cmd $name 'ERA D:T.BIN' 'A' 5000
    $want = [Math]::Ceiling($data.Length / $X_DATA) * $X_DATA
    if ($r.Data.Length -ne $want) { Fail $name "got $($r.Data.Length) bytes back, want $want"; return $false }
    for ($i = 0; $i -lt $want; $i++) {
        $v = if ($i -lt $data.Length) { $data[$i] } else { $X_PAD }
        if ($r.Data[$i] -ne $v) { Fail $name "byte $i is $($r.Data[$i]), want $v"; return $false }
    }
    $up = [int]($data.Length * 1000 / [Math]::Max(1, $s.Ms))
    $down = [int]($data.Length * 1000 / [Math]::Max(1, $r.Ms))
    Pass "$name ($($data.Length) B, up $up B/s, down $down B/s, NAKs $($s.Naks)/$($r.Naks), $dots dots on the console)"
    return $true
}


Assert-UsbId
$PortConsole = $Port
$Port = $Port2
Assert-UsbId
$Port = $PortConsole
$script:sp = Open-Console $Baud
$script:sp2 = New-Object System.IO.Ports.SerialPort $Port2, $SerBaud, 'None', 8, 'One'
$script:sp2.Handshake = 'None'
$script:sp2.DtrEnable = $true
$script:sp2.RtsEnable = $true
$script:sp2.ReadBufferSize = 65536
$script:sp2.Open()
try {
    Write-Host "Console $Port at $Baud, soft serial $Port2 at $SerBaud"

    # A - setup: soft serial on
    $on = ($null -ne (Setup-Serial 'A setup on' 'on' $true))
    if ($on) {
        $got = Receive-Until 'XR.COM, XS.COM installed on A:' 20000
        if ($script:timedOut) { Fail 'A install' "got '$(Show $got)'"; $on = $false }
        else { Pass 'A setup 3: soft serial on, saved; XR/XS of this firmware installed' }
    }

    if ($on -and (Monitor-Boot 'B')) {
        # B - send: the monitor sends bytes on $0F, the second port gets them
        $script:sp2.DiscardInBuffer()
        $vals = @(0x00, 0xFF, 0x55, 0xAA, 0x0D, 0x0A, 0x1A, 0x80) + (0..23 | ForEach-Object { ($_ * 11 + 3) -band 0xFF })
        foreach ($v in $vals) { $null = Monitor-Cmd 'B out' ('O 0F {0:X2}' -f $v) }
        Start-Sleep -Milliseconds 300
        $n = $script:sp2.BytesToRead
        $buf = New-Object byte[] ([Math]::Max($n, 1))
        $k = if ($n -gt 0) { $script:sp2.Read($buf, 0, $n) } else { 0 }
        $ok = ($k -eq $vals.Count)
        for ($i = 0; $ok -and $i -lt $k; $i++) { $ok = ($buf[$i] -eq $vals[$i]) }
        if ($ok) { Pass "B $($vals.Count) bytes sent on `$0F arrive exactly" } else { Fail 'B send' "got $k of $($vals.Count): $(($buf[0..([Math]::Max($k,1)-1)] | ForEach-Object { '{0:X2}' -f $_ }) -join ' ')" }

        # C - receive: one burst of 128 bytes, read back through $04/$0F
        $data = New-Object byte[] $BurstSize
        for ($i = 0; $i -lt $BurstSize; $i++) { $data[$i] = [byte](($i * 37 + 11) -band 0xFF) }
        $script:sp2.Write($data, 0, $BurstSize)
        Start-Sleep -Milliseconds 300
        $bad = 0
        for ($i = 0; $i -lt $BurstSize; $i++) {
            $r = Monitor-Cmd 'C in' 'I 0F'
            $v = if ($r -match '0F: ([0-9A-F]{2})') { [Convert]::ToInt32($Matches[1], 16) } else { -1 }
            if ($v -ne $data[$i]) { $bad++ }
        }
        $r = Monitor-Cmd 'C stat' 'I 04'
        if ($bad -eq 0 -and $r -match '04: 00') { Pass "C a burst of $BurstSize bytes received exactly, then `$04 empty" } else { Fail 'C receive' "$bad wrong, status '$(Show $r)'" }

        # F1 - disk read speed with the soft serial on
        $speedOn = Read-Speed 'F1 speed on'
    }

    if ($on -and (Cpm-Boot 'D')) {
        # D - XR/XS over UR1:/UP1:
        $null = Cpm-Cmd 'D stat rdr' 'STAT RDR:=UR1:' 'A' 10000
        $null = Cpm-Cmd 'D stat pun' 'STAT PUN:=UP1:' 'A' 10000
        $null = Soft-Round-Trip 'D 128 B' (Text-Data 128)
        $null = Soft-Round-Trip 'D 40000 B' (Text-Data 40000)
        $null = Soft-Round-Trip 'D binary 4096 B' (Binary-Data 4096)
        $null = Soft-Round-Trip 'D retry' (Text-Data 1000) 2
        if ($null -ne (Cpm-Start 'D cancel' 'XR D:C.BIN' $GoXr 5000)) {
            $s = On-Port2 { Xmodem-Send (Text-Data 1000) 0 3 }
            $got = Receive-Until (Cpm-Prompt 'A') 15000
            $r = Cpm-Cmd 'D dir' 'DIR D:C.BIN' 'A' 5000
            if ($s.Result -eq 'cancelled' -and $got.Contains('Cancelled') -and $null -ne $r -and $r -match '(?i)no file') { Pass 'D CAN over the soft serial: Cancelled, no file left' }
            else { Fail 'D cancel' "send $($s.Result), got '$(Show $got)', dir '$(Show $r)'" }
        }
    }

    # E - soft serial off: XR refuses UR1:/UP1:
    $off = ($null -ne (Setup-Serial 'E setup off' 'off'))
    if ($off -and (Monitor-Boot 'F2')) { $speedOff = Read-Speed 'F2 speed off' }
    if ($off -and (Cpm-Boot 'E')) {
        $null = Cpm-Cmd 'E stat rdr' 'STAT RDR:=UR1:' 'A' 10000
        $null = Cpm-Cmd 'E stat pun' 'STAT PUN:=UP1:' 'A' 10000
        $r = Cpm-Cmd 'E xr' 'XR D:E.BIN' 'A' 5000
        if ($null -ne $r -and $r.Contains('Soft serial is off (setup)')) { Pass 'E soft serial off: XR says so' } else { Fail 'E off' "got '$(Show $r)'" }
    }
    if ($speedOn -gt 0 -and $speedOff -gt 0) {
        Pass ("F1/F2 disk read {0} KB/s with the soft serial on, {1} KB/s off ({2:N0} %)" -f $speedOn, $speedOff, (100 * $speedOn / $speedOff))
    }
} finally {
    $script:sp2.Close()
    $script:sp.Close()
}

if ($script:failed -eq 0) { Write-Host 'ALL GREEN' } else { Write-Host "$($script:failed) check(s) failed" }
exit $script:failed
