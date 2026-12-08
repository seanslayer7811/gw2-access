# Copies the mod into the Guild Wars 2 folder: version.dll and nvdaControllerClient.dll next to Gw2-64.exe.
# Close the game first. -Uninstall removes them.
param([switch]$Uninstall, [string]$GameDir = "")

if ($GameDir -eq "") {
    $GameDir = "C:\Program Files (x86)\Steam\steamapps\common\Guild Wars 2"
    $key = Get-ItemProperty "HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\*" -ErrorAction SilentlyContinue |
        Where-Object { $_.DisplayName -like "Guild Wars 2*" -and $_.InstallLocation } | Select-Object -First 1
    if ($key) { $GameDir = $key.InstallLocation.TrimEnd('\') }
}
if (-not (Test-Path (Join-Path $GameDir "Gw2-64.exe"))) { throw "Gw2-64.exe not found in $GameDir" }
if (Get-Process Gw2-64 -ErrorAction SilentlyContinue) { throw "Close Guild Wars 2 first." }

$files = @("version.dll", "nvdaControllerClient.dll")
if ($Uninstall) {
    foreach ($f in $files) { Remove-Item (Join-Path $GameDir $f) -ErrorAction SilentlyContinue }
    Remove-Item (Join-Path $GameDir "GW2 Access") -Recurse -ErrorAction SilentlyContinue  # the walking maps' copy
    Write-Output "Removed GW2 Access from $GameDir"
    exit 0
}
foreach ($f in $files) {
    $existing = Join-Path $GameDir $f
    if ((Test-Path $existing) -and $f -eq "version.dll") {
        $desc = (Get-Item $existing).VersionInfo.FileDescription
        if ($desc -and $desc -notmatch "GW2 Access") { Write-Output "Note: replacing an existing version.dll ($desc)" }
    }
}
Copy-Item (Join-Path $PSScriptRoot "build\version.dll") $GameDir -Force
Copy-Item (Join-Path $PSScriptRoot "nvda\x64\nvdaControllerClient.dll") $GameDir -Force
# The walking maps (buildmaps.ps1) go next to the mod too: the mod looks there first, and a game
# started some ways (sandboxed tools, some launchers) cannot see files in %LOCALAPPDATA%.
$maps = Join-Path $env:LOCALAPPDATA "GW2 Access\navmaps"
if (Test-Path (Join-Path $maps "*.nav")) {
    $dest = Join-Path $GameDir "GW2 Access\navmaps"
    New-Item -ItemType Directory -Force $dest | Out-Null
    & robocopy $maps $dest *.nav maps.txt report.txt /NJH /NJS /NP /NFL /NDL | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Copying the walking maps failed (robocopy $LASTEXITCODE)" }
    Write-Output "Walking maps copied to $dest"
}
# The quest database (tools\questdb.ps1): hearts' and events' grounds, from the official API.
$qdb = Join-Path $PSScriptRoot "data\questdb.txt"
if (Test-Path $qdb) {
    New-Item -ItemType Directory -Force (Join-Path $GameDir "GW2 Access") | Out-Null
    Copy-Item $qdb (Join-Path $GameDir "GW2 Access\questdb.txt") -Force
}
Write-Output "Installed GW2 Access into $GameDir"
exit 0
