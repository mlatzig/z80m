# #######################################################################
# ###                                                                 ###
# ###        console-lib - shared helpers of the board test scripts   ###
# ###                                                                 ###
# #######################################################################
# Dot-sourced by tools\test-phase*.ps1. Expects the caller's $Port,
# $ExpectUsbId and $Avrdude (and $Baud for Open-Props); keeps the open
# port in $script:sp.
#
#   Assert-UsbId              refuse a port that is not the expected device
#   Open-Console / Set-Rate   open the port / change its rate
#   Reset-Board               RESET pulse via the USBasp
#   Receive-Until             collect input up to a marker or timeout
#   Expect-Banner/-Echo       reset + banner, monitor prompt + one typed echo
#   Type-Text/Monitor-Cmd     typed input, one monitor command and its answer
#   Open-Setup/Menu-Key       ESC into the setup, one key
#   Switch-Rate               store another rate and verify it after reset
#   Cpm-Prompt/-Start/-Cmd   CP/M prompt of a drive, one CCP command line
#   Xmodem-Send/-Receive      XMODEM (128-byte packets, checksum) to XR / from XS
#   Open-Props/Props-Line     the setup's properties page: open, one line,
#   Props-Clear/Leave-Props   delete all, leave into CP/M (uses $Baud)
#   Text-Data/Binary-Data     test files

$Latin1 = [System.Text.Encoding]::GetEncoding(28591)
$script:failed = 0
$script:carry = ''

# === Helpers ===========================================================

function Pass([string]$name) { Write-Host "PASS $name" }
function Fail([string]$name, [string]$why) {
    Write-Host "FAIL $name - $why"
    $script:failed++
}
function Show([string]$s) {
    # control characters visible, for failure messages
    return (($s.ToCharArray() | ForEach-Object {
        $c = [int]$_
        if ($c -lt 32 -or $c -gt 126) { '<{0:X2}>' -f $c } else { [string]$_ }
    }) -join '')
}

# Refuses to open a port that is not the expected USB device.
function Assert-UsbId {
    if (-not $ExpectUsbId) { return }
    $dev = Get-CimInstance Win32_PnPEntity | Where-Object { $_.Name -match "\($([regex]::Escape($Port))\)$" }
    if (-not $dev) { throw "$Port not found" }
    if ($dev.DeviceID -notmatch [regex]::Escape($ExpectUsbId)) {
        throw "$Port is $($dev.DeviceID), expected $ExpectUsbId - refusing to open it"
    }
}

function Open-Console([int]$rate) {
    $p = New-Object System.IO.Ports.SerialPort $Port, $rate, 'None', 8, 'One'
    $p.Handshake = 'None'
    # DTR and RTS asserted, as terminal programs do: with both off the bench
    # CH340 adapter passed nothing from the PC to the board (2026-12-25),
    # and whether they were on depended on the previous user of the port.
    $p.DtrEnable = $true
    $p.RtsEnable = $true
    $p.ReadTimeout = 50
    $p.WriteTimeout = 20000
    $p.ReadBufferSize = 65536
    $p.WriteBufferSize = 65536
    $p.Open()
    return $p
}

function Set-Rate([int]$rate) {
    $script:sp.BaudRate = $rate
    $script:carry = ''
    $script:sp.DiscardInBuffer()
}

# Pulses RESET via the USBasp (avrdude without memory operation).
function Reset-Board {
    $script:sp.DiscardInBuffer()
    $script:carry = ''
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    $null = & $Avrdude -c usbasp -p m328p 2>&1
    $code = $LASTEXITCODE
    $ErrorActionPreference = $old
    if ($code -ne 0) { throw "reset via avrdude failed (exit $code)" }
}

# Collects input until $marker appeared or $ms passed. Returns everything up
# to and including the marker (or all on timeout, then $script:timedOut).
function Receive-Until([string]$marker, [int]$ms) {
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $buf = New-Object byte[] 4096
    $script:timedOut = $false
    while ($true) {
        $i = $script:carry.IndexOf($marker)
        if ($i -ge 0) {
            $end = $i + $marker.Length
            $out = $script:carry.Substring(0, $end)
            $script:carry = $script:carry.Substring($end)
            return $out
        }
        if ($sw.ElapsedMilliseconds -gt $ms) {
            $out = $script:carry
            $script:carry = ''
            $script:timedOut = $true
            return $out
        }
        $n = $script:sp.BytesToRead
        if ($n -gt 0) {
            $n = $script:sp.Read($buf, 0, [Math]::Min($n, $buf.Length))
            $script:carry += $Latin1.GetString($buf, 0, $n)
        } else {
            Start-Sleep -Milliseconds 5
        }
    }
}

function Send-Text([string]$s) {
    $b = $Latin1.GetBytes($s)
    $script:sp.Write($b, 0, $b.Length)
}

function Banner-Line([int]$rate) {
    return "Z80M v1.0 (c) 2026 Mario Latzig  -  $rate baud  -  press ESC for setup, M for monitor"
}

# Key sent right after every banner: 'M' boots the monitor (test-phase0 to
# test-phase3 use it); '' lets the board boot CP/M (test-phase4 on).
$script:BootKey = 'M'

# Waits for the banner at $rate and sends $script:BootKey. Returns the text.
function Wait-Banner([int]$rate, [int]$ms) {
    $got = Receive-Until (Banner-Line $rate) $ms
    if (-not $script:timedOut -and $script:BootKey) { Send-Text $script:BootKey }
    return $got
}

# Reset and wait for the banner at $rate. Returns $true when it came.
function Expect-Banner([string]$name, [int]$rate) {
    Reset-Board
    $got = Wait-Banner $rate 5000
    if ($script:timedOut) { Fail $name "no banner at $rate, got '$(Show $got)'"; return $false }
    Pass $name
    return $true
}

# === Monitor ===========================================================

$MonitorTitle = '*** Z80M Monitor (C) M.Latzig ***'
$Prompt = "`r`n>"

# Types text one character at a time, 5 ms apart, as a person would. Bursts
# are a check of their own (test-phase2 H): the monitor keeps up with a
# short line sent in one piece, but a long paste at 115200 can overrun the
# 64-byte ring by design.
function Type-Text([string]$s) {
    foreach ($ch in $s.ToCharArray()) {
        Send-Text ([string]$ch)
        Start-Sleep -Milliseconds 5
    }
}

# Waits for the monitor title and the first prompt after a start.
function Expect-Monitor([string]$name, [int]$ms) {
    $got = Receive-Until $MonitorTitle $ms
    if ($script:timedOut) { Fail $name "no monitor title, got '$(Show $got)'"; return $false }
    $got = Receive-Until $Prompt 3000
    if ($script:timedOut) { Fail $name "no prompt after the title, got '$(Show $got)'"; return $false }
    return $true
}

# Types a command, waits for its echo, sends CR and returns the answer up
# to the next prompt (without the echo). $null and a FAIL on a timeout.
function Monitor-Cmd([string]$name, [string]$cmd) {
    Type-Text $cmd
    $echo = Receive-Until $cmd 1000
    if ($script:timedOut) { Fail $name "echo of '$cmd' missing, got '$(Show $echo)'"; return $null }
    Send-Text "`r"
    $got = Receive-Until $Prompt 2000
    if ($script:timedOut) { Fail $name "no prompt after '$cmd', got '$(Show $got)'"; return $null }
    return $got
}

# Waits for the monitor, types a probe, checks its echo, drops the line
# with ESC (fresh prompt).
function Expect-Echo([string]$name, [string]$probe) {
    if (-not (Expect-Monitor $name 6000)) { return }
    Type-Text $probe
    $got = Receive-Until $probe 1000
    if ($script:timedOut) { Fail $name "echo of '$probe' missing, got '$(Show $got)'"; return }
    Send-Text ([string][char]27)
    $got = Receive-Until $Prompt 1000
    if ($script:timedOut) { Fail $name "no prompt after ESC, got '$(Show $got)'"; return }
    Pass $name
}

function Other-Rate([int]$rate) { if ($rate -eq 9600) { return 115200 } else { return 9600 } }
# A setup menu line up to its value: label, blank, dots up to column 32
# of the label field, blank (setup.cpp SETUP_DOTS_END).
$MenuDotsEnd = 32
function Menu-Item([string]$label) { return "$label " + ('.' * ($MenuDotsEnd - $label.Length - 1)) + ' ' }
function Rate-Line([int]$rate) { return (Menu-Item 'Baud rate') + $rate }

# Reset, wait for the banner, press ESC. Returns the menu text or $null.
function Open-Setup([string]$name, [int]$rate) {
    if (-not (Expect-Banner "$name (banner $rate)" $rate)) { return $null }
    Send-Text ([string][char]27)
    $s = Receive-Until 'Choice: ' 3000
    if ($script:timedOut) { Fail $name "no menu, got '$(Show $s)'"; return $null }
    return $s
}

# One key in the menu, returns the redrawn menu.
function Menu-Key([string]$name, [string]$key) {
    Send-Text $key
    $s = Receive-Until 'Choice: ' 3000
    if ($script:timedOut) { Fail $name "no menu after '$key', got '$(Show $s)'"; return $null }
    return $s
}

# Stored rate $from -> $to: setup, toggle, save, reset, banner at $to.
function Switch-Rate([string]$name, [int]$from, [int]$to) {
    if ($null -eq (Open-Setup $name $from)) { return $false }
    $m = Menu-Key $name '1'
    if ($null -eq $m -or -not $m.Contains((Rate-Line $to))) { Fail $name "menu does not show $to"; return $false }
    Send-Text 'S'
    $got = Receive-Until "Saved. Baud rate $to takes effect after reset.`r`n" 3000
    if ($script:timedOut) { Fail $name "no save message, got '$(Show $got)'"; return $false }
    Set-Rate $to
    return (Expect-Banner "$name (banner $to)" $to)
}

# === CP/M ==============================================================

# The CCP prompt of drive $d, with the user number when not 0 ('A', 'B3';
# Z80M prints the drive in upper case, the Calkins CCP printed 'a>').
function Cpm-Prompt([string]$d) { return "`r`n$($d.ToUpper())>" }

# Types a CP/M command line, waits for its echo, sends CR and waits for
# $marker. Returns the output up to the marker, $null and a FAIL on a timeout.
function Cpm-Start([string]$name, [string]$cmd, [string]$marker, [int]$ms) {
    Type-Text $cmd
    $echo = Receive-Until $cmd 2000
    if ($script:timedOut) { Fail $name "echo of '$cmd' missing, got '$(Show $echo)'"; return $null }
    Send-Text "`r"
    $got = Receive-Until $marker $ms
    if ($script:timedOut) { Fail $name "no '$(Show $marker)' after '$cmd', got '$(Show $got)'"; return $null }
    return $got
}

# One command line, output up to the next prompt of drive $d.
function Cpm-Cmd([string]$name, [string]$cmd, [string]$d, [int]$ms) {
    return (Cpm-Start $name $cmd (Cpm-Prompt $d) $ms)
}

# === XMODEM ============================================================
# Classic XMODEM as XR/XS speak it: SOH, block, ~block, 128 data bytes,
# 8-bit sum; the receiver starts with NAK; EOT is NAKed once (XR takes the
# second); CAN counts twice in a row. Bytes already taken from the port by
# Receive-Until ($script:carry) come first.

$X_SOH = 0x01; $X_EOT = 0x04; $X_ACK = 0x06; $X_NAK = 0x15; $X_CAN = 0x18
$X_DATA = 128                 # data bytes per packet
$X_HEAD = 3                   # SOH, block, ~block
$X_SIZE = $X_HEAD + $X_DATA + 1   # with the checksum
$X_BLOCK_MAX = 255            # block numbers are 8 bit
$X_PAD = 0x1A                 # pads the last packet (CP/M end of file)
$X_TRIES = 10                 # sends / NAKs per packet
$X_MS_START = 65000           # first NAK: XR's 60 s plus margin
$X_MS_REPLY = 15000           # ACK/NAK or next packet: XR/XS wait 10 s
$X_MS_CHAR = 2000             # one byte inside a packet: XR/XS 1 s plus margin
$X_MS_QUIET = 1000            # purge: line quiet this long

# One byte within $ms, -1 on a timeout.
function Read-Byte([int]$ms) {
    if ($script:carry.Length -gt 0) {
        $c = [int]$script:carry[0]
        $script:carry = $script:carry.Substring(1)
        return $c
    }
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    while ($sw.ElapsedMilliseconds -lt $ms) {
        if ($script:sp.BytesToRead -gt 0) { return $script:sp.ReadByte() }
        Start-Sleep -Milliseconds 1
    }
    return -1
}

# $n bytes, each within $ms; $null on a timeout.
function Read-Bytes([int]$n, [int]$ms) {
    $b = New-Object byte[] $n
    for ($i = 0; $i -lt $n; $i++) {
        $c = Read-Byte $ms
        if ($c -lt 0) { return $null }
        $b[$i] = [byte]$c
    }
    return $b
}

# Drops input until the line is quiet for $ms.
function Purge-Input([int]$ms) {
    while ((Read-Byte $ms) -ge 0) { }
}

# Sends bytes.
function Send-Bytes([byte[]]$b) { $script:sp.Write($b, 0, $b.Length) }

# The result of a transfer.
function X-Result([string]$result, [int]$naks, $sw, [byte[]]$data = $null) {
    return @{ Result = $result; Naks = $naks; Ms = $sw.ElapsedMilliseconds; Data = $data }
}

# The packet of block $blk (1-based) of $data, the last one padded.
function Xmodem-Packet([byte[]]$data, [int]$blk) {
    $p = New-Object byte[] $X_SIZE
    $p[0] = $X_SOH
    $p[1] = [byte]($blk -band $X_BLOCK_MAX)
    $p[2] = [byte]($X_BLOCK_MAX - ($blk -band $X_BLOCK_MAX))
    $ofs = ($blk - 1) * $X_DATA
    $sum = 0
    for ($i = 0; $i -lt $X_DATA; $i++) {
        $v = if ($ofs + $i -lt $data.Length) { $data[$ofs + $i] } else { $X_PAD }
        $p[$X_HEAD + $i] = [byte]$v
        $sum += $v
    }
    $p[$X_SIZE - 1] = [byte]($sum -band $X_BLOCK_MAX)
    return $p
}

# Sends $data to a receiver that is already started (XR). $badBlock gets a
# wrong checksum on its first send; at $cancelBlock the sender sends CAN
# instead. Returns X-Result with Result 'ok', 'cancelled' or an error.
function Xmodem-Send([byte[]]$data, [int]$badBlock = 0, [int]$cancelBlock = 0) {
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $naks = 0
    while ($true) {
        $c = Read-Byte $X_MS_START
        if ($c -lt 0) { return (X-Result 'no NAK from the receiver' $naks $sw) }
        if ($c -eq $X_NAK) { break }
    }
    $blocks = [Math]::Ceiling($data.Length / $X_DATA)
    for ($blk = 1; $blk -le $blocks; $blk++) {
        if ($blk -eq $cancelBlock) {
            Send-Bytes ([byte[]]($X_CAN, $X_CAN, $X_CAN))
            return (X-Result 'cancelled' $naks $sw)
        }
        $p = Xmodem-Packet $data $blk
        $tries = 0
        $acked = $false
        while (-not $acked) {
            if ($tries -ge $X_TRIES) { return (X-Result "block $blk not accepted" $naks $sw) }
            $send = $p
            if ($blk -eq $badBlock -and $tries -eq 0) {
                $send = [byte[]]$p.Clone()
                $send[$X_SIZE - 1] = [byte](($send[$X_SIZE - 1] + 1) -band $X_BLOCK_MAX)
            }
            Send-Bytes $send
            $tries++
            while ($true) {
                $c = Read-Byte $X_MS_REPLY
                if ($c -eq $X_ACK) { $acked = $true; break }
                if ($c -eq $X_NAK) { $naks++; break }
                if ($c -eq $X_CAN) { return (X-Result "receiver cancelled at block $blk" $naks $sw) }
                if ($c -lt 0) { break }
            }
        }
    }
    for ($tries = 0; $tries -lt $X_TRIES; $tries++) {
        Send-Bytes ([byte[]]($X_EOT))
        $c = Read-Byte $X_MS_REPLY
        if ($c -eq $X_ACK) { return (X-Result 'ok' $naks $sw) }
    }
    return (X-Result 'EOT not acknowledged' $naks $sw)
}

# Receives from a sender that is already started (XS). Returns X-Result
# with Result 'ok' or an error and Data = the whole records.
function Xmodem-Receive {
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $out = New-Object System.IO.MemoryStream
    $naks = 0
    $expect = 1
    $errors = 0
    Send-Bytes ([byte[]]($X_NAK))
    while ($true) {
        $c = Read-Byte $X_MS_REPLY
        if ($c -eq $X_EOT) {
            Send-Bytes ([byte[]]($X_ACK))
            return (X-Result 'ok' $naks $sw $out.ToArray())
        }
        if ($c -eq $X_CAN) { return (X-Result 'sender cancelled' $naks $sw $out.ToArray()) }
        if ($c -ne $X_SOH -and $c -ge 0) { continue }
        $good = $false
        if ($c -eq $X_SOH) {
            $r = Read-Bytes ($X_SIZE - 1) $X_MS_CHAR
            if ($null -ne $r -and $r[0] -eq ($X_BLOCK_MAX - $r[1])) {
                $sum = 0
                for ($i = 0; $i -lt $X_DATA; $i++) { $sum += $r[$X_HEAD - 1 + $i] }
                if (($sum -band $X_BLOCK_MAX) -eq $r[$X_SIZE - 2]) {
                    $good = $true
                    if ($r[0] -eq ($expect -band $X_BLOCK_MAX)) {
                        $out.Write($r, $X_HEAD - 1, $X_DATA)
                        $expect++
                    } elseif ($r[0] -ne (($expect - 1) -band $X_BLOCK_MAX)) {
                        return (X-Result "block $($r[0]) out of sequence" $naks $sw $out.ToArray())
                    }
                }
            }
        }
        if ($good) {
            $errors = 0
            Send-Bytes ([byte[]]($X_ACK))
        } else {
            $errors++
            if ($errors -gt $X_TRIES) { return (X-Result 'too many errors' $naks $sw $out.ToArray()) }
            Purge-Input $X_MS_QUIET
            $naks++
            Send-Bytes ([byte[]]($X_NAK))
        }
    }
}

# What XR and XS print when the PC side may start.
$GoXr = "upload now`r`n"
$GoXs = "download now`r`n"

# $data -> XR $target (prompt of drive A). Returns $true when received.
function Put-Data([string]$name, [byte[]]$data, [string]$target) {
    if ($null -eq (Cpm-Start $name "XR $target" $GoXr 5000)) { return $false }
    $s = Xmodem-Send $data
    $got = Receive-Until (Cpm-Prompt 'A') 15000
    if ($s.Result -ne 'ok' -or -not $got.Contains('Received')) { Fail $name "send: $($s.Result), got '$(Show $got)'"; return $false }
    $script:putMs = $s.Ms
    return $true
}

# $data -> XR D:T.BIN -> XS -> back; checks the copy. Returns $true.
function Round-Trip([string]$name, [byte[]]$data, [int]$badBlock = 0) {
    if ($null -eq (Cpm-Start $name 'XR D:T.BIN' $GoXr 5000)) { return $false }
    $s = Xmodem-Send $data $badBlock
    $got = Receive-Until (Cpm-Prompt 'A') 10000
    if ($s.Result -ne 'ok' -or -not $got.Contains('Received T.BIN')) { Fail $name "send: $($s.Result), got '$(Show $got)'"; return $false }
    if ($badBlock -gt 0 -and $s.Naks -lt 1) { Fail $name 'the bad block was not NAKed'; return $false }
    if ($null -eq (Cpm-Start $name 'XS D:T.BIN' $GoXs 5000)) { return $false }
    $r = Xmodem-Receive
    $got = Receive-Until (Cpm-Prompt 'A') 10000
    if ($r.Result -ne 'ok' -or -not $got.Contains('Sent T.BIN')) { Fail $name "receive: $($r.Result), got '$(Show $got)'"; return $false }
    $null = Cpm-Cmd $name 'ERA D:T.BIN' 'A' 5000

    $want = [Math]::Ceiling($data.Length / $X_DATA) * $X_DATA
    if ($r.Data.Length -ne $want) { Fail $name "got $($r.Data.Length) bytes back, want $want"; return $false }
    for ($i = 0; $i -lt $want; $i++) {
        $v = if ($i -lt $data.Length) { $data[$i] } else { $X_PAD }
        if ($r.Data[$i] -ne $v) { Fail $name "byte $i is $($r.Data[$i]), want $v"; return $false }
    }
    $up = [int]($data.Length * 1000 / [Math]::Max(1, $s.Ms))
    $down = [int]($data.Length * 1000 / [Math]::Max(1, $r.Ms))
    Pass "$name ($($data.Length) B, up $up B/s, down $down B/s, NAKs $($s.Naks)/$($r.Naks))"
    return $true
}

# === Properties (setup page 6) =========================================

$PageEnd = "`r`n> "           # the prompt of the properties page
$MsgMs = 4000                 # a refusal message stays 1.5 s, then the page

# Opens the setup and its page 6. Returns the page text or $null. Sets
# $script:BootKey to '' (the boot goes on into CP/M); a caller that needs
# the monitor afterwards sets it back to 'M'.
function Open-Props([string]$name) {
    $script:BootKey = ''
    if ($null -eq (Open-Setup $name $Baud)) { return $null }
    Send-Text '6'
    $p = Receive-Until $PageEnd 3000
    if ($script:timedOut) { Fail $name "no properties page, got '$(Show $p)'"; return $null }
    return $p
}

# One line on the page. Returns the text up to the next page prompt.
function Props-Line([string]$name, [string]$line) {
    Type-Text $line
    $i = $line.IndexOf('=')
    if ($i -lt 0) { $want = $line.ToUpper() } else { $want = $line.Substring(0, $i).ToUpper() + $line.Substring($i) }
    $echo = Receive-Until $want 2000          # the page upper-cases the key as it is typed
    if ($script:timedOut) { Fail $name "echo of '$want' missing, got '$(Show $echo)'"; return $null }
    Send-Text "`r"
    $p = Receive-Until $PageEnd $MsgMs
    if ($script:timedOut) { Fail $name "no page after '$line', got '$(Show $p)'"; return $null }
    return $p
}

# The KEY=VALUE lines of a page.
function Page-Entries([string]$p) {
    $i = $p.LastIndexOf("`f")
    if ($i -ge 0) { $p = $p.Substring($i) }
    return @($p -split "`r`n" | Where-Object { $_ -match '^  [A-Z0-9_]{1,8}=' } | ForEach-Object { $_.Substring(2) })
}

# Deletes every property shown on the page. Returns the last page.
function Props-Clear([string]$name, [string]$p) {
    foreach ($e in (Page-Entries $p)) {
        $p = Props-Line $name ($e.Split('=')[0] + '=')
        if ($null -eq $p) { return $null }
    }
    return $p
}

# Leaves the page (empty line) and the setup without saving; the boot goes
# on into CP/M. Returns the menu text, $null when A> did not come.
function Leave-Props([string]$name) {
    Send-Text "`r"
    $m = Receive-Until 'Choice: ' 3000
    if ($script:timedOut) { Fail $name "no menu after the page, got '$(Show $m)'"; return $null }
    Send-Text 'Q'
    $got = Receive-Until (Cpm-Prompt 'A') 20000
    if ($script:timedOut) { Fail $name "no A> after Q, got '$(Show $got)'"; return $null }
    return $m
}

# DRI's SUBMIT.COM, patched so it writes $$$.SUB to A: where the CCP reads
# it (fcb drive byte at file offset $04BB, 00 -> 01; docs/cpm-changes.md). Throws on a
# file that does not hold 00 there. Returns the patched bytes.
$SubmitDrive = 0x04BB
function Read-SubmitCom([string]$file) {
    $sub = [System.IO.File]::ReadAllBytes($file)
    if ($sub.Length -le $SubmitDrive -or $sub[$SubmitDrive] -ne 0) { throw ("$file is not the expected SUBMIT.COM (byte at `${0:X4} not 00)" -f $SubmitDrive) }
    $sub[$SubmitDrive] = 1
    return ,$sub
}

# Test data: printable text, or all byte values.
function Text-Data([int]$n) {
    $b = New-Object byte[] $n
    for ($i = 0; $i -lt $n; $i++) { $b[$i] = [byte](32 + ($i * 7) % 95) }
    return $b
}
function Binary-Data([int]$n) {
    $b = New-Object byte[] $n
    for ($i = 0; $i -lt $n; $i++) { $b[$i] = [byte]($i % 256) }
    return $b
}
