# #######################################################################
# ###                                                                 ###
# ###          test-phase7b - acceptance of phase 7b on the board     ###
# ###                                                                 ###
# #######################################################################
# FM: two panels on an ANSI terminal. A small ANSI screen model turns FM's
# output into a grid with an inverse flag per cell; the checks read it. It
# wraps and scrolls as a terminal does and remembers a write into the last
# cell or a scroll, which every FM session must not cause.
# Needs STAT.COM and XS.COM on A: (user 0). B3 and B4 are emptied at the
# start and the end; the script makes H01-H40.TMP on D: for the paging and
# erases them again; C: is never touched. FM.COM and LS.COM are put on A:
# by XR and erased at the end. Every property is deleted at the start and
# at the end. -FmFile and -LsFile default to z80\build\. -Baud is the rate
# the board is set to. The checks are named after the rows of the spec
# (section 8.2).
#
# Usage: powershell -NoProfile -File tools\test-phase7b.ps1 -Port COM4 -Baud 115200
#        [-FmFile <FM.COM>] [-LsFile <LS.COM>] [-ExpectUsbId 'VID_1A86&PID_7523']
# Exit code: number of failed checks (0 = all green).

param(
    [Parameter(Mandatory = $true)][string]$Port,
    [ValidateSet(9600, 115200)][int]$Baud = 115200,
    [string]$FmFile = '',
    [string]$LsFile = '',
    [string]$ExpectUsbId = 'VID_1A86&PID_7523',
    [string]$Avrdude = 'C:\Program Files\avrdude\avrdude.exe'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'console-lib.ps1')
$build = Join-Path (Split-Path -Parent $PSScriptRoot) 'z80\build'
if (-not $FmFile) { $FmFile = Join-Path $build 'fm.com' }
if (-not $LsFile) { $LsFile = Join-Path $build 'ls.com' }

$Esc = [string][char]27
$KeyUp = "$Esc[A"; $KeyDown = "$Esc[B"; $KeyPgUp = "$Esc[5~"; $KeyPgDn = "$Esc[6~"
$KeyTab = "`t"; $KeyK = [string][char]11; $KeyEsc = $Esc
$ChrCtrlC = [string][char]3; $ChrCtrlE = [string][char]5; $ChrCtrlX = [string][char]24
# the 80 x 24 screen without COLS/ROWS
$Cols = 80; $PanelW = 39; $Sep = 40; $RightCol = 41; $LastRow = 23; $StatusRow = 24
$EchoBytes = 260 * 128         # ECHO.DAT: SAVE 130 = 260 records
$QuietMs = 600                 # FM is done when the line is quiet this long
$ReadMs = 2500                 # after a key that reads a directory (about 1 s each)
# B3, made in this order by SAVE <pages> <name> (2n records)
$Files = @(@('ECHO.DAT', 130), @('CHARLIE.TXT', 1), @('ALPHA.TXT', 3), @('BRAVO.COM', 9), @('DELTA.TXT', 1), @('FOXTROT.TXT', 1))
$H_Files = 40                  # D: H01-H40.TMP for the paging

# === ANSI screen model =================================================

# A blank screen of $w x $h; cursor home, attributes off.
function Ansi-Reset([int]$w, [int]$h) {
    $script:W = $w; $script:H = $h
    $script:scr = New-Object 'char[,]' ($h + 1), ($w + 1)
    $script:inv = New-Object 'bool[,]' ($h + 1), ($w + 1)
    for ($r = 1; $r -le $h; $r++) { for ($c = 1; $c -le $w; $c++) { $script:scr[$r, $c] = ' ' } }
    $script:row = 1; $script:col = 1; $script:attr = $false
}

# Wrapped past the last column or scrolled: what FM must never cause.
function Ansi-Clean { $script:lastCell = $false; $script:scrolled = $false }

# Applies terminal output: ESC [ ... H J K m, CR, LF, BS, text.
function Ansi-Feed([string]$s) {
    $i = 0
    while ($i -lt $s.Length) {
        $ch = $s[$i]
        if ($ch -eq [char]27 -and ($i + 1) -lt $s.Length -and $s[$i + 1] -eq '[') {
            $j = $i + 2
            while ($j -lt $s.Length -and ([int]$s[$j] -lt 0x40 -or [int]$s[$j] -gt 0x7E)) { $j++ }
            if ($j -ge $s.Length) { break }
            $par = $s.Substring($i + 2, $j - $i - 2)
            $fin = $s[$j]
            $p = @($par.Split(';') | ForEach-Object { if ($_ -eq '') { 0 } else { [int]$_ } })
            switch ($fin) {
                'H' { $script:row = [Math]::Max(1, $p[0]); $script:col = if ($p.Count -gt 1) { [Math]::Max(1, $p[1]) } else { 1 } }
                'J' { if ($p[0] -eq 2) { Ansi-Reset $script:W $script:H } }
                'K' { for ($c = $script:col; $c -le $script:W; $c++) { $script:scr[$script:row, $c] = ' '; $script:inv[$script:row, $c] = $false } }
                'm' { $script:attr = ($p[0] -eq 7) }
            }
            $i = $j + 1
            continue
        }
        if ($ch -eq "`r") { $script:col = 1 }
        elseif ($ch -eq "`n") { if ($script:row -lt $script:H) { $script:row++ } else { $script:scrolled = $true } }
        elseif ($ch -eq [char]8) { if ($script:col -gt 1) { $script:col-- } }
        elseif ([int]$ch -ge 32 -and [int]$ch -lt 127) {
            if ($script:col -gt $script:W) {          # a terminal wraps here
                $script:col = 1
                if ($script:row -lt $script:H) { $script:row++ } else { $script:scrolled = $true }
            }
            if ($script:row -eq $script:H -and $script:col -eq $script:W) { $script:lastCell = $true }
            $script:scr[$script:row, $script:col] = $ch
            $script:inv[$script:row, $script:col] = $script:attr
            $script:col++
        }
        $i++
    }
}

# Row $r as text, trailing blanks cut.
function Ansi-Row([int]$r) {
    $b = New-Object System.Text.StringBuilder
    for ($c = 1; $c -le $script:W; $c++) { $ch = $script:scr[$r, $c]; $null = $b.Append($ch) }
    return $b.ToString().TrimEnd()
}

# Columns $c1-$c2 of row $r: the text there.
function Ansi-Cut([int]$r, [int]$c1, [int]$c2) {
    $b = New-Object System.Text.StringBuilder
    for ($c = $c1; $c -le $c2; $c++) { $ch = $script:scr[$r, $c]; $null = $b.Append($ch) }
    return $b.ToString()
}

# Is every cell $c1-$c2 of row $r inverse?
function Ansi-Inv([int]$r, [int]$c1, [int]$c2) {
    for ($c = $c1; $c -le $c2; $c++) { if (-not $script:inv[$r, $c]) { return $false } }
    return $true
}

# The screen as text (for a FAIL message).
function Ansi-Dump {
    $l = for ($r = 1; $r -le $script:H; $r++) { '{0,2}|{1}' -f $r, (Ansi-Row $r) }
    return ($l -join "`n")
}

# Everything that arrives until the line is quiet; fed into the model.
function Read-Quiet([int]$quiet = $QuietMs, [int]$max = 20000) {
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $last = 0
    $got = $script:carry
    $script:carry = ''
    $buf = New-Object byte[] 4096
    while ($sw.ElapsedMilliseconds -lt $max) {
        $n = $script:sp.BytesToRead
        if ($n -gt 0) {
            $n = $script:sp.Read($buf, 0, [Math]::Min($n, $buf.Length))
            $got += $Latin1.GetString($buf, 0, $n)
            $last = $sw.ElapsedMilliseconds
        } elseif (($sw.ElapsedMilliseconds - $last) -gt $quiet -and $got.Length -gt 0) {
            break
        } else {
            Start-Sleep -Milliseconds 5
        }
    }
    Ansi-Feed $got
    return $got
}

# A key (or bytes) to FM, then the screen when it is quiet again ($quiet
# longer for a copy, which is silent while records move).
function Fm-Key([string]$k, [int]$quiet = $QuietMs) { Send-Text $k; return (Read-Quiet $quiet) }

# Types a line into an FM input and ends it with CR.
function Fm-Line([string]$s, [int]$quiet = $QuietMs) { Type-Text $s; return (Fm-Key "`r" $quiet) }

# Starts FM on a $w x $h model; $true when both heads came.
function Fm-Start([string]$name, [int]$w = $Cols, [int]$h = $StatusRow) {
    Ansi-Reset $w $h
    Ansi-Clean
    Type-Text 'FM'
    $null = Receive-Until 'FM' 2000
    Send-Text "`r"
    # FM clears the screen first; only then does a quiet line mean "drawn"
    # (the CCP's CRLF comes at once, the load takes about half a second)
    $pre = Receive-Until "$Esc[2J" 20000
    if ($script:timedOut) { Fail $name "FM did not start, got '$(Show $pre)'"; return $false }
    Ansi-Feed $pre
    $null = Read-Quiet
    if ((Ansi-Row 1) -notmatch '^[A-D]\d*: \d+ files? \d+K') { Fail $name "no heads`n$(Ansi-Dump)"; return $false }
    return $true
}

# Leaves FM with ^K Q; $true when A> came. Fails when FM wrote into the
# last cell or made the terminal scroll during the session.
function Fm-Quit([string]$name) {
    if ($script:lastCell -or $script:scrolled) { Fail $name "FM wrapped or scrolled the screen (last cell $($script:lastCell), scrolled $($script:scrolled))" }
    Send-Text ($KeyK + 'Q')
    $got = Receive-Until (Cpm-Prompt 'A') 10000
    if ($script:timedOut) { Fail $name "no A> after ^K Q, got '$(Show $got)'"; return $false }
    Ansi-Feed $got
    return $true
}

# === CP/M helpers ======================================================

# Opens the properties page, deletes all, sets $lines, leaves into CP/M.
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
function Clear-Area([string]$name, [string]$du, [string]$pattern = '*.*') {
    $null = Cpm-Cmd $name "${du}:" $du 5000
    $null = Cpm-Cmd $name "A0:STAT $pattern `$R/W" $du 15000
    $null = Cpm-Cmd $name "A0:STAT $pattern `$DIR" $du 15000
    if ($pattern -eq '*.*') {
        $got = Cpm-Start $name 'ERA *.*' '(y/n)?' 5000
        if ($null -ne $got) { Type-Text 'Y'; Send-Text "`r"; $null = Receive-Until (Cpm-Prompt $du) 10000 }
    } else {
        $null = Cpm-Cmd $name "ERA $pattern" $du 10000
    }
    $null = Cpm-Cmd $name 'A0:' 'A' 5000
}

# XS of $file in $du back to the PC; the bytes or $null.
function Get-File([string]$name, [string]$du, [string]$file) {
    $null = Cpm-Cmd $name "${du}:" $du 5000
    if ($null -eq (Cpm-Start $name "A0:XS $file" $GoXs 5000)) { return $null }
    $r = Xmodem-Receive
    $null = Receive-Until (Cpm-Prompt $du) 15000
    $null = Cpm-Cmd $name 'A0:' 'A' 5000
    if ($r.Result -ne 'ok') { Fail $name "XS $du $file - $($r.Result)"; return $null }
    return ,$r.Data
}

$fm = [System.IO.File]::ReadAllBytes($FmFile)
$ls = [System.IO.File]::ReadAllBytes($LsFile)

Assert-UsbId
$script:sp = Open-Console $Baud
try {
    Write-Host "Board expected at $Baud baud on $Port, FM.COM $($fm.Length) B"

    # setup - FM_LEFT=B3, FM_RIGHT=B4, FM and LS on A:, B3 with six files,
    #         B4 empty, D: H01-H40.TMP
    $up = Set-Props 'setup' @('FM_LEFT=B3', 'FM_RIGHT=B4')
    if ($up) { $up = (Put-Data 'setup fm.com' $fm 'FM.COM') -and (Put-Data 'setup ls.com' $ls 'LS.COM') }
    if ($up) {
        Clear-Area 'setup b3' 'B3'
        Clear-Area 'setup b4' 'B4'
        Clear-Area 'setup d' 'D' 'H*.TMP'
        $null = Cpm-Cmd 'setup to b3' 'B3:' 'B3' 5000
        foreach ($f in $Files) { $null = Cpm-Cmd 'setup save' "SAVE $($f[1]) $($f[0])" 'B3' 15000 }
        $null = Cpm-Cmd 'setup back' 'A0:' 'A' 5000
        for ($i = 1; $i -le $H_Files; $i++) { $null = Cpm-Cmd 'setup d' ('SAVE 0 D:H{0:D2}.TMP' -f $i) 'A' 5000 }
    }

    # A - start: heads, files, the cursor row inverse; ^K Q clears, A>
    if ($up -and (Fm-Start 'A start')) {
        $l1 = Ansi-Cut 1 1 $PanelW; $r1 = Ansi-Cut 1 $RightCol $Cols
        $ok = $l1.StartsWith('B3: 6 files 40K') -and $r1.StartsWith('B4: 0 files 0K') -and (Ansi-Cut 2 1 13) -eq ' ALPHA   .TXT' -and (Ansi-Cut 7 1 13) -eq ' FOXTROT .TXT' -and (Ansi-Cut 2 $Sep $Sep) -eq '|'
        $ok = $ok -and (Ansi-Inv 2 1 $PanelW) -and -not (Ansi-Inv 3 1 $PanelW) -and (Ansi-Row $StatusRow) -eq ''
        if ($ok) { Pass 'A start: heads B3 6 files 40K / B4 0 files 0K, six files sorted, | at column 40, cursor row inverse' }
        else { Fail 'A start' "`n$(Ansi-Dump)" }
        if (Fm-Quit 'A quit') {
            # cleared, then the CCP's CRLF and A> on row 2
            $blank = (Ansi-Row 1) -eq '' -and (Ansi-Row 2) -eq 'A>'
            for ($r = 3; $r -le $StatusRow; $r++) { if ((Ansi-Row $r) -ne '') { $blank = $false } }
            if ($blank) { Pass 'A ^K Q clears the screen, A> back' } else { Fail 'A quit' "screen not clear`n$(Ansi-Dump)" }
        }
    }

    if ($up -and (Fm-Start 'B start')) {
        # B - cursor, Tab, pages over 40 files on D:
        $null = Fm-Key $KeyDown; $null = Fm-Key $KeyDown
        $b1 = (Ansi-Inv 4 1 $PanelW) -and -not (Ansi-Inv 2 1 $PanelW)
        $null = Fm-Key $KeyUp
        $b1 = $b1 -and (Ansi-Inv 3 1 $PanelW) -and -not (Ansi-Inv 4 1 $PanelW)
        $null = Fm-Key $ChrCtrlX
        $b1 = $b1 -and (Ansi-Inv 4 1 $PanelW)
        $null = Fm-Key $ChrCtrlE
        $null = Fm-Key $KeyTab
        $b1 = $b1 -and -not (Ansi-Inv 3 1 $PanelW)
        $null = Fm-Key $KeyTab
        $b1 = $b1 -and (Ansi-Inv 3 1 $PanelW)
        if ($b1) { Pass 'B cursor: arrows and ^E/^X move the inverse row, Tab takes it to the other panel and back' } else { Fail 'B cursor' "`n$(Ansi-Dump)" }
        $null = Fm-Key ($KeyK + 'U')
        $null = Fm-Line 'D:' $ReadMs
        $p0 = (Ansi-Cut 1 1 20).StartsWith("D: $H_Files files 0K") -and (Ansi-Cut 2 2 4) -eq 'H01' -and (Ansi-Cut $LastRow 2 4) -eq 'H22' -and (Ansi-Inv 2 1 $PanelW)
        $null = Fm-Key $KeyPgDn
        $p1 = (Ansi-Cut 2 2 4) -eq 'H02' -and (Ansi-Cut $LastRow 2 4) -eq 'H23' -and (Ansi-Inv $LastRow 1 $PanelW)
        $null = Fm-Key $KeyPgDn
        $p2 = (Ansi-Cut 2 2 4) -eq 'H19' -and (Ansi-Cut $LastRow 2 4) -eq 'H40' -and (Ansi-Inv $LastRow 1 $PanelW)
        $null = Fm-Key $KeyPgUp
        $p3 = (Ansi-Cut 2 2 4) -eq 'H18' -and (Ansi-Inv 2 1 $PanelW)
        $null = Fm-Key $ChrCtrlC      # a page down, no warm boot
        $p4 = (Ansi-Cut 1 1 2) -eq 'D:' -and (Ansi-Inv $LastRow 1 $PanelW)
        if ($p0 -and $p1 -and $p2 -and $p3 -and $p4) { Pass "B ^K U D: shows $H_Files files; PgDn, PgDn, PgUp and ^C page by 22 (H01/H02/H19/H18 on top)" }
        else { Fail 'B pages' "$p0 $p1 $p2 $p3 $p4`n$(Ansi-Dump)" }

        # H - DU: refused
        $null = Fm-Key ($KeyK + 'U')
        $null = Fm-Line 'E:'
        $h1 = (Ansi-Row $StatusRow).StartsWith('bad DU:')
        $null = Fm-Key ($KeyK + 'U')
        $null = Fm-Line 'B3' $ReadMs
        $h2 = (Ansi-Cut 1 1 20).StartsWith('B3: 6 files')
        if ($h1 -and $h2) { Pass 'H ^K U E: is refused (bad DU:), B3 without colon goes back' } else { Fail 'H du' "`n$(Ansi-Dump)" }

        # C - mark two, copy to B4; overwrite asks
        $null = Fm-Key ' '; $null = Fm-Key ' '
        $c0 = (Ansi-Cut 2 1 1) -eq '*' -and (Ansi-Cut 3 1 1) -eq '*' -and (Ansi-Inv 4 1 $PanelW)
        $null = Fm-Key ($KeyK + 'C')
        $q = Ansi-Row 24
        $null = Fm-Key 'Y' $ReadMs
        $c1 = $q -eq 'copy 2 files to B4:? (Y/N)' -and (Ansi-Row $StatusRow) -eq 'copied 2 files' -and (Ansi-Cut 1 $RightCol $Cols).StartsWith('B4: 2 files 4K') -and (Ansi-Cut 2 ($RightCol + 1) ($RightCol + 12)) -eq 'ALPHA   .TXT' -and (Ansi-Cut 3 ($RightCol + 1) ($RightCol + 12)) -eq 'BRAVO   .COM'
        $null = Fm-Key $KeyUp; $null = Fm-Key $KeyUp
        $null = Fm-Key ($KeyK + 'c')
        $null = Fm-Key 'y'
        $q2 = Ansi-Row 24
        $null = Fm-Key 'N' $ReadMs
        $c2 = $q2 -eq 'ALPHA.TXT exists, overwrite? (Y/N/A)' -and (Ansi-Row $StatusRow) -eq 'copied 0 files'
        $null = Fm-Key ' '; $null = Fm-Key ' '
        $null = Fm-Key ($KeyK + 'C'); $null = Fm-Key 'Y'
        $null = Fm-Key 'A' $ReadMs
        $c3 = (Ansi-Row $StatusRow) -eq 'copied 2 files' -and (Ansi-Cut 2 1 1) -ne '*'
        $null = Fm-Key $KeyUp; $null = Fm-Key $KeyUp
        # ESC at the overwrite question: the copy stops (N would ask for
        # BRAVO next), nothing copied, the marks kept
        $null = Fm-Key ' '; $null = Fm-Key ' '; $null = Fm-Key $KeyUp; $null = Fm-Key $KeyUp
        $null = Fm-Key ($KeyK + 'C'); $null = Fm-Key 'Y'
        $null = Fm-Key $KeyEsc $ReadMs
        $c4 = (Ansi-Row $StatusRow) -eq 'copied 0 files' -and (Ansi-Cut 2 1 1) -eq '*' -and (Ansi-Cut 3 1 1) -eq '*'
        $null = Fm-Key ($KeyK + 'F'); $null = Fm-Line ''
        if ($c0 -and $c1 -and $c2 -and $c3 -and $c4) { Pass 'C Space marks (*), ^K C copies 2 files to B4 (1K, 3K); an existing file asks, N keeps it, A overwrites all, ESC stops with nothing copied; marks cleared after a copy, kept after none' }
        else { Fail 'C copy' "$c0 $c1 $c2 $c3 $c4 '$q' '$q2'`n$(Ansi-Dump)" }

        # E - rename; an existing name is refused
        $null = Fm-Key $KeyDown; $null = Fm-Key $KeyDown      # CHARLIE
        $null = Fm-Key ($KeyK + 'R')
        $null = Fm-Line 'chas.txt' $ReadMs
        $e1 = (Ansi-Row $StatusRow) -eq 'renamed' -and (Ansi-Cut 4 2 13) -eq 'CHAS    .TXT'
        $null = Fm-Key ($KeyK + 'R')
        $null = Fm-Line 'DELTA.TXT' $ReadMs
        $e2 = (Ansi-Row $StatusRow) -eq 'that name exists'
        if ($e1 -and $e2) { Pass 'E ^K R renames CHARLIE.TXT to CHAS.TXT (typed lower case); an existing name is refused' }
        else { Fail 'E rename' "$e1 $e2`n$(Ansi-Dump)" }

        # G - mark by pattern, clear
        $null = Fm-Key ($KeyK + 'F')
        $null = Fm-Line '*.TXT'
        $marks = @(2..7 | Where-Object { (Ansi-Cut $_ 1 1) -eq '*' }).Count
        $null = Fm-Key ($KeyK + 'F')
        $null = Fm-Line ''
        $left = @(2..7 | Where-Object { (Ansi-Cut $_ 1 1) -eq '*' }).Count
        if ($marks -eq 4 -and $left -eq 0) { Pass 'G ^K F *.TXT marks the 4 .TXT files, an empty pattern clears' }
        else { Fail 'G pattern' "$marks marked, $left left`n$(Ansi-Dump)" }

        # F, D - in B4: R/O on ALPHA, SYS on BRAVO; delete asks, R/O is kept
        $null = Fm-Key $KeyTab
        $null = Fm-Key ($KeyK + 'A'); $null = Fm-Key 'R' $ReadMs
        $f1 = (Ansi-Row $StatusRow) -eq 'attributes of 1 file changed' -and (Ansi-Cut 2 ($RightCol + 1) $Cols).TrimEnd().EndsWith('1K R/O')
        $null = Fm-Key $KeyDown
        $null = Fm-Key ($KeyK + 'A'); $null = Fm-Key 'S' $ReadMs
        $f2 = (Ansi-Cut 3 ($RightCol + 1) $Cols).TrimEnd().EndsWith('3K     SYS')
        $null = Fm-Key ' '; $null = Fm-Key $KeyUp; $null = Fm-Key ' '
        $null = Fm-Key ($KeyK + 'D')
        $q = Ansi-Row 24
        $null = Fm-Key 'N' $ReadMs
        $d1 = $q -eq 'delete 2 files? (Y/N)' -and (Ansi-Cut 1 $RightCol $Cols).StartsWith('B4: 2 files')
        $null = Fm-Key ($KeyK + 'F'); $null = Fm-Line '*.*'
        $null = Fm-Key ($KeyK + 'D'); $null = Fm-Key 'Y' $ReadMs
        $d2 = (Ansi-Row $StatusRow) -eq 'deleted 1 file, R/O kept: 1' -and (Ansi-Cut 1 $RightCol $Cols).StartsWith('B4: 1 file 1K') -and (Ansi-Cut 2 ($RightCol + 1) ($RightCol + 12)) -eq 'ALPHA   .TXT'
        if ($f1 -and $f2) { Pass 'F ^K A R sets R/O, ^K A S sets SYS (shown in the panel)' } else { Fail 'F attr' "$f1 $f2`n$(Ansi-Dump)" }
        if ($d1 -and $d2) { Pass 'D ^K D asks, N keeps both; Y deletes BRAVO and keeps the R/O ALPHA' } else { Fail 'D delete' "$d1 $d2 '$q'`n$(Ansi-Dump)" }

        # J - ECHO.DAT (33K) copied, then both back to the PC
        $null = Fm-Key $KeyTab
        $null = Fm-Key ($KeyK + 'F'); $null = Fm-Line 'ECHO.DAT'
        $null = Fm-Key ($KeyK + 'C')
        $sw = [System.Diagnostics.Stopwatch]::StartNew()
        Send-Text 'Y'
        Ansi-Feed (Receive-Until 'copied 1 file' 60000)
        $copyMs = $sw.ElapsedMilliseconds
        $null = Read-Quiet $ReadMs
        $j0 = (Ansi-Row $StatusRow) -eq 'copied 1 file' -and (Ansi-Cut 1 $RightCol $Cols).StartsWith('B4: 2 files 34K')
        if (-not $j0) { Write-Host "J screen after the copy:`n$(Ansi-Dump)" }
        $null = Fm-Quit 'J quit'
        $r = Cpm-Cmd 'F ls' 'LS B4:' 'A' 10000
        if ($null -ne $r -and $r.Contains('ALPHA   .TXT    1K R/O')) { Pass 'F LS B4: sees the R/O FM set' } else { Fail 'F ls' "got '$(Show $r)'" }
        $a = Get-File 'J xs b3' 'B3' 'ECHO.DAT'
        $b = Get-File 'J xs b4' 'B4' 'ECHO.DAT'
        $same = $null -ne $a -and $null -ne $b -and $a.Length -eq $EchoBytes -and $b.Length -eq $EchoBytes
        for ($i = 0; $same -and $i -lt $a.Length; $i++) { if ($a[$i] -ne $b[$i]) { $same = $false } }
        if ($same -and $j0) { Pass "J ^K C copies ECHO.DAT (260 records, two directory entries) byte for byte in $copyMs ms" } else { Fail 'J copy' "screen $j0, same $same, sizes $($a.Length) / $($b.Length)" }
    }

    # I - COLS=64 and COLS=132: the panels' width
    foreach ($c in @(@(64, 32), @(132, 66))) {
        if (-not $up -or -not (Set-Props "I $($c[0])" @('FM_LEFT=B3', 'FM_RIGHT=B4', "COLS=$($c[0])"))) { continue }
        if (Fm-Start "I $($c[0])" $c[0] 24) {
            $sep = $c[1]
            $ok = (Ansi-Cut 2 $sep $sep) -eq '|' -and (Ansi-Cut 1 ($sep + 1) ($sep + 3)) -eq 'B4:' -and (Ansi-Inv 2 1 ($sep - 1))
            if ($c[0] -eq 132) { $ok = $ok -and (Ansi-Cut 2 1 ($sep - 1)).TrimEnd().Length -le 51 }      # the entry stops at 50 (+ mark)
            if ($ok) { Pass "I COLS=$($c[0]): | at column $sep, the right panel from $($sep + 1)" } else { Fail "I cols $($c[0])" "`n$(Ansi-Dump)" }
            $null = Fm-Quit "I $($c[0]) quit"
        }
    }

    # end - areas emptied, programs erased, properties deleted
    if ($up -and (Set-Props 'end' @())) {
        Clear-Area 'end b3' 'B3'
        Clear-Area 'end b4' 'B4'
        Clear-Area 'end d' 'D' 'H*.TMP'
        $null = Cpm-Cmd 'end fm' 'ERA FM.COM' 'A' 5000
        $null = Cpm-Cmd 'end ls' 'ERA LS.COM' 'A' 5000
    }
} finally {
    $script:sp.Close()
}

if ($script:failed -eq 0) { Write-Host 'ALL GREEN' } else { Write-Host "$($script:failed) check(s) failed" }
exit $script:failed
