# Builds the playable release: both games from the originals, our DLLs, launcher, settings and readme.
# Usage: pwsh -File tools/make_dist.ps1
# Writes "dist\PC Calcio 2000\" and dist\PCCalcio2000-Revived.zip. Needs Python 3, 7-Zip and Visual Studio 2022 (C++).
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $root "dist"
$game = Join-Path $dist "PC Calcio 2000"
$zip = Join-Path $dist "PCCalcio2000-Revived.zip"
$sevenZip = "$env:ProgramFiles\7-Zip\7z.exe"
if (-not (Test-Path $sevenZip)) { throw "7-Zip not found: $sevenZip" }

& (Join-Path $root "build.bat")
if ($LASTEXITCODE) { throw "build failed" }

# only what this script made is replaced
foreach ($old in $game, $zip) { if (Test-Path $old) { Remove-Item $old -Recurse -Force } }
python (Join-Path $root "tools\build.py") --out $game      # stops if a file of the games is missing
if ($LASTEXITCODE) { throw "tools\build.py failed" }

foreach ($f in "PCC2000.exe", "PCC2000Revived.ini", "README-Revived.txt") {
    if (-not (Test-Path (Join-Path $game $f))) { throw "missing in the release: $f" }
}
foreach ($f in "manager.ini", "sip.ini", "sound.ini", "PCC2000Revived.log", "Save\partido.dat", "Save\parplus.dat") {
    if (Test-Path (Join-Path $game $f)) { throw "made by playing, not for the release: $f" }
}

& $sevenZip a -tzip -mx=7 -mmt=8 $zip $game | Out-Null
if ($LASTEXITCODE) { throw "zip failed" }
"$zip ($([math]::Round((Get-Item $zip).Length / 1MB)) MB), SHA-256 $((Get-FileHash $zip -Algorithm SHA256).Hash.ToLower())"
