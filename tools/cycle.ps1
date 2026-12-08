# Development loop: close the game, install the built mod, start the game through Steam, and
# (unless -NoPlay) press Play on the selected character, then wait until the world has loaded.
param([switch]$NoPlay)
$root = Split-Path $PSScriptRoot -Parent
$dev = Join-Path $PSScriptRoot "dev.ps1"
Get-Process Gw2-64 -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep 3
& (Join-Path $root "install.ps1")
Start-Process "steam://rungameid/1284210"
$deadline = (Get-Date).AddSeconds(120)
do {
    Start-Sleep 3
    $items = & $dev items 2>$null
} until (($items -match "Character select") -or (Get-Date) -gt $deadline)
if (-not ($items -match "Character select")) { Write-Output "Character select did not come up."; exit 1 }
Write-Output "At character select."
if ($NoPlay) { exit 0 }
Start-Sleep 2
& $dev "key 2" | Out-Null   # first item: Play
Start-Sleep 1
& $dev "key 4" | Out-Null   # Enter
$deadline = (Get-Date).AddSeconds(120)
do {
    Start-Sleep 3
    $log = Get-Content (Join-Path $env:LOCALAPPDATA "GW2 Access\game.log") -Encoding UTF8 -ErrorAction SilentlyContinue
} until (($log -match "screen: \(the world\)") -or (Get-Date) -gt $deadline)
Start-Sleep 8   # let the map finish loading
Write-Output ("In the world: " + [bool]($log -match "screen: \(the world\)"))
