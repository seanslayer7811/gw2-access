# Looks through a frame's memory (and the object at +0x228) for pointers to encoded game strings
# (wchar codes >= 0x100 ending in 0 within a few words). Usage: .\tools\findcoded.ps1 <frame id>
param([Parameter(Mandatory = $true)][int]$Id)
$dev = Join-Path $PSScriptRoot "dev.ps1"
function Qwords($addr, $len) {
    $out = @()
    $r = (& $dev ("peek {0:x} {1:x}" -f $addr, $len)) -split "`r?`n"
    $bytes = @()
    foreach ($l in $r) { $m = [regex]::Match($l, '^[0-9a-f]+ \+[0-9a-f]+: ((?:[0-9a-f?]{2} ){1,16})'); if ($m.Success) { $bytes += ($m.Groups[1].Value.Trim() -split ' ') } }
    for ($i = 0; $i + 8 -le $bytes.Count; $i += 8) {
        $q = $bytes[$i..($i + 7)]; [array]::Reverse($q)
        if ($q -contains '??') { continue }
        $out += , @($i, [Convert]::ToInt64(($q -join ''), 16))
    }
    return $out
}
$line = ((& $dev "frame $Id") -split "`r?`n")[0]
$frame = [Convert]::ToInt64([regex]::Match($line, '@(\w+)').Groups[1].Value, 16)
"frame $Id at {0:x}" -f $frame
$targets = @()
foreach ($q in (Qwords $frame 0x2e0)) { $targets += , @("frame+{0:x}" -f $q[0], $q[1]) }
$obj = (Qwords ($frame + 0x228) 8)[0][1]
foreach ($q in (Qwords $obj 0x100)) { $targets += , @("obj+{0:x}" -f $q[0], $q[1]) }
foreach ($t in $targets) {
    $p = $t[1]
    if ($p -lt 0x10000 -or $p -gt 0x7fffffffffff) { continue }
    $r = ((& $dev ("peek {0:x} 10" -f $p)) -split "`r?`n")[0]
    $m = [regex]::Match($r, ': ((?:[0-9a-f?]{2} ){16})')
    if (-not $m.Success) { continue }
    $b = $m.Groups[1].Value.Trim() -split ' '
    if ($b -contains '??') { continue }
    $w = @(); for ($i = 0; $i -lt 16; $i += 2) { $w += [Convert]::ToInt32($b[$i + 1] + $b[$i], 16) }
    $z = [Array]::IndexOf($w, 0)
    if ($z -ge 1 -and $z -le 6 -and $w[0] -ge 0x100 -and (($w[0..($z - 1)] | Where-Object { $_ -lt 0x100 }).Count -eq 0)) {
        "{0,-12} -> {1:x}: {2}" -f $t[0], $p, (($w[0..$z] | ForEach-Object { '{0:x4}' -f $_ }) -join ' ')
    }
}
