# #######################################################################
# ###                                                                 ###
# ###               flash - firmware via USBasp, EEPROM kept           ###
# ###                                                                 ###
# #######################################################################
# Writes the flash only. Never touches fuses or EEPROM. Refuses to flash
# when EESAVE is not programmed (hfuse bit 3 = 1), because the chip erase
# before the flash write would then wipe the settings.
#
# Usage: powershell -NoProfile -File tools\flash.ps1 [-Hex <file>] [-Avrdude <exe>]
# Exit code: 0 ok, otherwise avrdude's exit code or 2 (EESAVE off / no hex).

param(
    [string]$Hex = '',
    [string]$Avrdude = 'C:\Program Files\avrdude\avrdude.exe'
)

$ErrorActionPreference = 'Stop'
if (-not $Hex) { $Hex = Join-Path (Split-Path -Parent $PSScriptRoot) 'firmware\build\z80m.hex' }
if (-not (Test-Path $Hex)) { Write-Host "FAIL: hex not found: $Hex"; exit 2 }

# avrdude writes its progress to stderr; keep it as plain text
function Invoke-Avrdude([string[]]$avrArgs) {
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    $out = & $Avrdude @avrArgs 2>&1 | ForEach-Object { "$_" }
    $code = $LASTEXITCODE
    $ErrorActionPreference = $old
    return @{ Code = $code; Out = $out }
}

# --- EESAVE guard ----------------------------------------------------
$tmp = [System.IO.Path]::GetTempFileName()
try {
    $r = Invoke-Avrdude @('-c', 'usbasp', '-p', 'm328p', '-U', "hfuse:r:${tmp}:h")
    if ($r.Code -ne 0) { $r.Out | Write-Host; Write-Host "FAIL: reading hfuse (avrdude exit $($r.Code))"; exit $r.Code }
    $hfuse = [Convert]::ToInt32((Get-Content $tmp -Raw).Trim(), 16)
} finally {
    Remove-Item $tmp -ErrorAction SilentlyContinue
}
if ($hfuse -band 0x08) {
    Write-Host ("FAIL: hfuse 0x{0:X2}: EESAVE not programmed, flashing would erase the EEPROM" -f $hfuse)
    exit 2
}

# --- flash -------------------------------------------------------------
$r = Invoke-Avrdude @('-c', 'usbasp', '-p', 'm328p', '-U', "flash:w:${Hex}:i")
if ($r.Code -ne 0) { $r.Out | Write-Host; Write-Host "FAIL: flashing (avrdude exit $($r.Code))"; exit $r.Code }
Write-Host ("OK: flashed $Hex (hfuse 0x{0:X2}, EEPROM kept)" -f $hfuse)
exit 0
