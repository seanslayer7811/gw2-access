# Lists the HUD menu bar buttons (top left icons) as "frame id: tooltip", or presses one by name.
# Usage: .\tools\menubar.ps1            list them (hovers each; the game must be in front)
#        .\tools\menubar.ps1 Hero       press the one whose tooltip starts with "Hero"
param([string]$Press = "")
$dev = Join-Path $PSScriptRoot "dev.ps1"
function TreeLines { (& $dev tree) -split "`r?`n" }
$bar = @()
foreach ($l in TreeLines) {
    $m = [regex]::Match($l, 'frame (\d+) @\w+ proc \+104ceb0 state (\w+) rect (\d+),736-(\d+),768')
    if ($m.Success -and -not ([Convert]::ToInt32($m.Groups[2].Value, 16) -band 0x40200) -and [int]$m.Groups[3].Value -lt 300) { $bar += [int]$m.Groups[1].Value }
}
$names = @{}
foreach ($id in $bar) {
    & $dev "hover $id" | Out-Null
    Start-Sleep -Milliseconds 700
    $tt = TreeLines | Select-String 'proc \+291580' -Context 0, 4 | ForEach-Object { $_.Context.PostContext } |
        Where-Object { $_ -match 'text "' } | ForEach-Object { [regex]::Match($_, 'text "([^"]*)"').Groups[1].Value }
    $names[$id] = ($tt -join ' | ')
    if ($Press -eq "") { "${id}: $($names[$id])" }
    elseif ($names[$id] -like "$Press*") { & $dev "press $id"; exit 0 }
}
if ($Press -ne "") { "No menu bar button named $Press" }
