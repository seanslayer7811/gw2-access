# Builds the walking maps auto walk uses, from the game's own map files in Gw2.dat, into
# %LOCALAPPDATA%\GW2 Access\navmaps. Only reads Gw2.dat. Takes about half an hour; run it again
# after a game update changes the maps. Builds navbuild first if needed (Visual Studio Build Tools).
param([string]$GameDir = "")

if ($GameDir -eq "") {
    $GameDir = "C:\Program Files (x86)\Steam\steamapps\common\Guild Wars 2"
    $key = Get-ItemProperty "HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\*" -ErrorAction SilentlyContinue |
        Where-Object { $_.DisplayName -like "Guild Wars 2*" -and $_.InstallLocation } | Select-Object -First 1
    if ($key) { $GameDir = $key.InstallLocation.TrimEnd('\') }
}
$dat = Join-Path $GameDir "Gw2.dat"
if (-not (Test-Path $dat)) { throw "Gw2.dat not found in $GameDir" }
$exe = Join-Path $PSScriptRoot "build\navbuild.exe"
if (-not (Test-Path $exe)) { & cmd /c (Join-Path $PSScriptRoot "tools\navbuild\build.cmd"); if (-not $?) { throw "navbuild did not build" } }
$out = Join-Path $env:LOCALAPPDATA "GW2 Access\navmaps"
New-Item -ItemType Directory -Force $out | Out-Null
& $exe scan $dat $out
& $exe build $dat $out
Write-Output "Walking maps are in $out (report.txt lists each map)."
