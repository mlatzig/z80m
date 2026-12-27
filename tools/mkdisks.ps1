# #######################################################################
# ###                                                                 ###
# ###        mkdisks - four empty CP/M disk images for the SD card    ###
# ###                                                                 ###
# #######################################################################
# Writes CPMA.DSK .. CPMD.DSK, each 4 194 304 bytes of E5 (an empty CP/M
# directory and free space): 1024 tracks x 32 sectors x 128 bytes, the
# format of tools\diskdefs (diskdef z80m).
#
# Copy them onto a freshly formatted FAT32 card (root directory); on a
# fresh card the files are stored contiguously, which the firmware needs.
# Existing files are not overwritten unless -Force is given.
#
# Usage: powershell -NoProfile -File tools\mkdisks.ps1 -Dir E:\ [-Force]

param(
    [Parameter(Mandatory = $true)][string]$Dir,
    [switch]$Force
)

$ErrorActionPreference = 'Stop'
$size = 1024 * 32 * 128
$data = New-Object byte[] $size
$Dir = (Resolve-Path -LiteralPath $Dir).Path	# .NET resolves relative paths elsewhere
for ($i = 0; $i -lt $size; $i++) { $data[$i] = 0xE5 }

foreach ($letter in 'A', 'B', 'C', 'D') {
    $path = Join-Path $Dir "CPM$letter.DSK"
    if ((Test-Path $path) -and -not $Force) {
        Write-Host "skipped $path (exists, use -Force)"
        continue
    }
    [System.IO.File]::WriteAllBytes($path, $data)
    Write-Host "written $path ($size bytes)"
}
