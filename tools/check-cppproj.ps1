# #######################################################################
# ###                                                                 ###
# ###           check-cppproj - Makefile vs. Atmel project            ###
# ###                                                                 ###
# #######################################################################
# The Makefile is the reference build. This script fails (exit 1) when
# firmware\Z80M.cppproj lists other sources/headers, another F_CPU or
# another C++ standard than firmware\Makefile.
#
# Usage: powershell -NoProfile -File tools\check-cppproj.ps1

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$makefile = Join-Path $root 'firmware\Makefile'
$cppproj = Join-Path $root 'firmware\Z80M.cppproj'
$errors = 0

function Fail([string]$msg) {
    Write-Host "DRIFT: $msg"
    $script:errors++
}

if (-not (Test-Path $makefile)) { Write-Host "FAIL: Makefile not found: $makefile"; exit 1 }
if (-not (Test-Path $cppproj)) { Write-Host "FAIL: cppproj not found: $cppproj"; exit 1 }

# --- Makefile: join continuation lines, read variables ---------------
$text = (Get-Content -Raw $makefile) -replace "\\\r?\n", ' '
function Get-MakeVar([string]$name) {
    $m = [regex]::Match($text, "(?m)^$name\s*[:?]?=\s*(.*)$")
    if (-not $m.Success) { return $null }
    return $m.Groups[1].Value.Trim()
}
$makeFiles = @()
foreach ($v in 'SRCS', 'HDRS') {
    $val = Get-MakeVar $v
    if ($null -eq $val) { Fail "Makefile has no $v"; continue }
    $makeFiles += ($val -split '\s+' | Where-Object { $_ } | ForEach-Object { $_ -replace '/', '\' })
}
$fcpu = Get-MakeVar 'F_CPU'
$cxxflags = Get-MakeVar 'CXXFLAGS'

# --- cppproj ----------------------------------------------------------
[xml]$xml = Get-Content -Raw $cppproj
$ns = New-Object System.Xml.XmlNamespaceManager($xml.NameTable)
$ns.AddNamespace('m', 'http://schemas.microsoft.com/developer/msbuild/2003')
$projFiles = @($xml.SelectNodes('//m:Compile', $ns) | ForEach-Object { $_.Include })
$symbols = @($xml.SelectNodes('//m:avrgcccpp.compiler.symbols.DefSymbols/m:ListValues/m:Value', $ns) | ForEach-Object { $_.InnerText })
$other = @($xml.SelectNodes('//m:avrgcccpp.compiler.miscellaneous.OtherFlags', $ns) | ForEach-Object { $_.InnerText }) -join ' '

# --- compare ----------------------------------------------------------
foreach ($f in $makeFiles) { if ($projFiles -notcontains $f) { Fail "$f in Makefile, missing in cppproj" } }
foreach ($f in $projFiles) { if ($makeFiles -notcontains $f) { Fail "$f in cppproj, missing in Makefile" } }

if (-not $fcpu) { Fail 'Makefile has no F_CPU' }
elseif ($symbols -notcontains "F_CPU=$fcpu") { Fail "cppproj DefSymbols lack F_CPU=$fcpu" }
if ($symbols -notcontains 'NDEBUG') { Fail 'cppproj DefSymbols lack NDEBUG' }

$std = [regex]::Match("$cxxflags", '-std=\S+').Value
if (-not $std) { Fail 'Makefile CXXFLAGS have no -std=' }
elseif ($other -notmatch [regex]::Escape($std)) { Fail "cppproj OtherFlags lack $std" }

if ($errors -gt 0) { Write-Host "FAIL: $errors drift(s)"; exit 1 }
Write-Host "OK: cppproj matches Makefile ($($makeFiles.Count) files, F_CPU=$fcpu, $std)"
exit 0
