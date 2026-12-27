# #######################################################################
# ###                                                                 ###
# ###        check-style - mechanical check of the AVR style rules    ###
# ###                                                                 ###
# #######################################################################
# Checks every .h/.cpp under firmware\include, firmware\src and test\host:
#   box      '// ###' and '/****/' lines are exactly 74 characters
#   define   no '#define _...' (the underscore prefix is for static helpers)
#   param    every '@param <name>' is followed by (I) or (O)
#   column   a trailing '//' comment after code starts at column 45
#            (tab width 4) and is padded with tabs only
#   section  section headers in the order Definitions, SRAM, Data,
#            Prototypes, Public, Private, ISR
# What a script cannot see (Doxygen on prototypes, naming, one-line comments
# on implementations) stays a read-through.
#
# Usage: powershell -NoProfile -File tools\check-style.ps1 [files...]
# Exit code: 0 clean, 1 findings.

param([string[]]$Files)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $Files) {
    $Files = @('firmware\include', 'firmware\src', 'test\host') | ForEach-Object {
        Get-ChildItem -Path (Join-Path $root $_) -Include '*.h', '*.cpp' -Recurse -File
    } | ForEach-Object { $_.FullName }
}
$order = @('Definitions', 'SRAM', 'Data', 'Prototypes', 'Public', 'Private', 'ISR')
$script:findings = 0

function Report([string]$file, [int]$line, [string]$rule, [string]$text) {
    $rel = $file.Substring($root.Length + 1)
    Write-Host ("{0}:{1}: {2}: {3}" -f $rel, $line, $rule, $text)
    $script:findings++
}

# Visual width of a string with tab stops every 4 columns.
function Get-Width([string]$s) {
    $w = 0
    foreach ($ch in $s.ToCharArray()) {
        if ($ch -eq "`t") { $w = $w + 4 - ($w % 4) } else { $w++ }
    }
    return $w
}

# Index of a '//' that is not inside a string or char literal, or -1.
function Get-CommentIndex([string]$s) {
    $inStr = $false; $inChr = $false
    for ($i = 0; $i -lt $s.Length - 1; $i++) {
        $c = $s[$i]
        if ($c -eq '\') { $i++; continue }
        if (-not $inChr -and $c -eq '"') { $inStr = -not $inStr; continue }
        if (-not $inStr -and $c -eq "'") { $inChr = -not $inChr; continue }
        if (-not $inStr -and -not $inChr -and $c -eq '/' -and $s[$i + 1] -eq '/') { return $i }
    }
    return -1
}

foreach ($f in $Files) {
    $lines = [System.IO.File]::ReadAllLines($f)
    $lastSection = -1
    for ($n = 0; $n -lt $lines.Length; $n++) {
        $l = $lines[$n]; $ln = $n + 1

        if ($l -match '^// #+$' -or $l -match '^// ###.*###$' -or $l -match '^/\*{10,}/$' -or $l -match '^/\* \S.*\*/$') {
            if ($l.Length -ne 74) { Report $f $ln 'box' "length $($l.Length), expected 74" }
        }
        if ($l -match '^/\* (\w+)\s+\*/$') {
            $idx = [array]::IndexOf($order, $Matches[1])
            if ($idx -lt 0) { Report $f $ln 'section' "unknown section '$($Matches[1])'" }
            elseif ($idx -le $lastSection) { Report $f $ln 'section' "'$($Matches[1])' out of order" }
            else { $lastSection = $idx }
        }
        if ($l -match '^\s*#\s*define\s+_') { Report $f $ln 'define' $l.Trim() }
        if ($l -match '@param\s+(\w+)(.*)$') {
            if ($Matches[2] -notmatch '^\s+\((I|O|IO)\)') { Report $f $ln 'param' "@param $($Matches[1]) without (I)/(O)" }
        }
        $ci = Get-CommentIndex $l
        if ($ci -gt 0 -and $l.Substring(0, $ci).Trim().Length -gt 0) {
            $before = $l.Substring(0, $ci)
            $code = $before.TrimEnd()
            $pad = $before.Substring($code.Length)
            $col = (Get-Width $before) + 1
            if ($pad -match ' ') { Report $f $ln 'column' 'padding before // contains spaces' }
            elseif ((Get-Width $code) -lt 44 -and $col -ne 45) { Report $f $ln 'column' "comment at column $col, expected 45" }
        }
    }
}

if ($script:findings -gt 0) { Write-Host "FAIL: $($script:findings) finding(s)"; exit 1 }
Write-Host "OK: $($Files.Count) files clean"
exit 0
