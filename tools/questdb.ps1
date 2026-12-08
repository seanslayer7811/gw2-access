# Builds data\questdb.txt from the official Guild Wars 2 API (public, no account): every renown
# heart (its title as the tracker shows it, level, middle and area outline) and every dynamic event
# (name, level, middle and size), in map coordinates (inches, the same as the game's positions).
# install.ps1 copies it next to the mod. Run again after a game update adds maps or hearts.
#   H <tab> map <tab> level <tab> x <tab> y <tab> outline "x,y x,y ..." <tab> title
#   E <tab> map <tab> level <tab> x <tab> y <tab> z <tab> radius <tab> outline (may be empty) <tab> name
$ErrorActionPreference = "Stop"
$api = "https://api.guildwars2.com"
$out = Join-Path $PSScriptRoot "..\data\questdb.txt"
New-Item -ItemType Directory -Force (Split-Path $out) | Out-Null
$inv = [Globalization.CultureInfo]::InvariantCulture
function F($v) { ([double]$v).ToString("0.#", $inv) }
function Clean($s) { ($s -replace "[\t\r\n]+", " ").Trim() }

# every map
$maps = @(); $p = 0
do {
    $r = Invoke-WebRequest "$api/v2/maps?page=$p&page_size=200" -UseBasicParsing
    $maps += ($r.Content | ConvertFrom-Json); $p++
} while ($p -lt [int]$r.Headers['X-Page-Total'])
$lines = New-Object System.Collections.Generic.List[string]

# hearts: per public map, from its region's map entry (continent coordinates -> map coordinates)
$done = @{}
foreach ($m in $maps | Where-Object { $_.type -eq "Public" -and $_.region_id -and $_.continent_id }) {
    if ($done[$m.id]) { continue }; $done[$m.id] = $true
    try { $d = Invoke-RestMethod "$api/v2/continents/$($m.continent_id)/floors/$($m.default_floor)/regions/$($m.region_id)/maps/$($m.id)" }
    catch { continue }
    if (-not $d.tasks) { continue }
    $cr = $m.continent_rect; $mr = $m.map_rect
    $sx = ($mr[1][0] - $mr[0][0]) / ($cr[1][0] - $cr[0][0]); $sy = ($mr[1][1] - $mr[0][1]) / ($cr[1][1] - $cr[0][1])
    $conv = { param($c) @(($mr[0][0] + ($c[0] - $cr[0][0]) * $sx), ($mr[0][1] + ($cr[1][1] - $c[1]) * $sy)) }
    foreach ($t in $d.tasks.PSObject.Properties.Value) {
        $c = & $conv $t.coord
        $poly = ($t.bounds | ForEach-Object { $q = & $conv $_; "$(F $q[0]),$(F $q[1])" }) -join " "
        $lines.Add("H`t$($m.id)`t$($t.level)`t$(F $c[0])`t$(F $c[1])`t$poly`t$(Clean $t.objective)")
    }
}
$hearts = $lines.Count

# events (v1 event_details: map coordinates already)
$ev = (Invoke-WebRequest "$api/v1/event_details.json" -UseBasicParsing).Content | ConvertFrom-Json
foreach ($e in $ev.events.PSObject.Properties.Value) {
    $l = $e.location
    if (-not $l -or -not $l.center) { continue }
    $r = if ($l.radius) { $l.radius } else { 0 }
    $poly = ""
    if ($l.type -eq "poly" -and $l.points) {
        $poly = ($l.points | ForEach-Object { "$(F $_[0]),$(F $_[1])" }) -join " "
        foreach ($pt in $l.points) { $dx = $pt[0] - $l.center[0]; $dy = $pt[1] - $l.center[1]; $r = [math]::Max($r, [math]::Sqrt($dx * $dx + $dy * $dy)) }
    }
    $lines.Add("E`t$($e.map_id)`t$($e.level)`t$(F $l.center[0])`t$(F $l.center[1])`t$(F $l.center[2])`t$(F $r)`t$poly`t$(Clean $e.name)")
}
[IO.File]::WriteAllLines($out, $lines, (New-Object Text.UTF8Encoding $false))
Write-Output "$hearts hearts, $($lines.Count - $hearts) events -> $out"
