# walktest.ps1 "name" x y height [maxSeconds] : one auto walk through the mod's debug channel, watched in its log.
# The game must be running with the mod loaded and your character in the world.
# Example: .\tools\walktest.ps1 "Orchard Waypoint" 1234.5 -678.9 42 300
param([string]$Name, [double]$X, [double]$Y, [double]$H, [int]$Max = 240)
$dev = Join-Path $PSScriptRoot "dev.ps1"
$log = "$env:LOCALAPPDATA\GW2 Access\game.log"
$start = (Get-Content $log).Count
$t0 = Get-Date
& $dev "walkto $X $Y $H" | Out-Null
$end = $t0.AddSeconds($Max)
$new = @()
while ((Get-Date) -lt $end) {
    Start-Sleep 2
    $new = Get-Content $log | Select-Object -Skip $start
    if ($new -match "SAY: (Arrived|Stuck|Stopped|The only|Still not|As near|Can't|You are)") { break }
}
$secs = [int]((Get-Date) - $t0).TotalSeconds
$outcome = ($new | Select-String "SAY: (Arrived|Stuck|Stopped|The only|Still not|As near|Can't|You are)" | Select-Object -Last 1).Line
$route = ($new | Select-String "walking map route" | Select-Object -First 1).Line
$blocks = ($new | Select-String "walk: blocked").Count
$jumps = ($new | Select-String "jumping").Count
$opens = ($new | Select-String "walk: opening").Count
$levels = ($new | Select-String "beside the route").Count
$arr = ($new | Select-String "walk: arrived" | Select-Object -Last 1).Line
"=== $Name ($X, $Y, h $H): $secs s"
if ($route) { "  " + $route.Substring(13, [math]::Min(140, $route.Length - 13)) }
"  outcome: " + $(if ($outcome) { $outcome.Substring(13) } else { "still walking after $Max s" })
if ($arr) { "  " + $arr.Substring(13) }
"  stops $blocks, jumps $jumps, opened $opens, wrong level $levels"
$new | Select-String "walk: (stopped at|.*ahead \(try|stopped,|the new route goes back|beside)" | Select-Object -First 6 | ForEach-Object { "  " + $_.Line.Substring(13, [math]::Min(240, $_.Line.Length - 13)) }
if (-not $outcome) { & $dev "key 24" | Out-Null }  # KEY_WALK_STOP: stop a walk that ran past the time limit
