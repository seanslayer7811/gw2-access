# Scans memory at an address for pointers to encoded game strings (wchar codes >= 0x100 ending in 0).
# Usage: .\tools\scancoded.ps1 <hex addr> [hex length, default b08]
param([Parameter(Mandatory = $true)][string]$Addr, [string]$Len = "b08")
$dev = Join-Path $PSScriptRoot "dev.ps1"
$base = [Convert]::ToInt64($Addr, 16)
$r = (& $dev ("peek {0:x} {1}" -f $base, $Len)) -split "`r?`n"
$bytes = @()
foreach ($l in $r) { $m = [regex]::Match($l, '^[0-9a-f]+ \+[0-9a-f]+: ((?:[0-9a-f?]{2} ){1,16})'); if ($m.Success) { $bytes += ($m.Groups[1].Value.Trim() -split ' ') } }
for ($i = 0; $i + 8 -le $bytes.Count; $i += 8) {
    $q = $bytes[$i..($i + 7)]; [array]::Reverse($q)
    if ($q -contains '??') { continue }
    $p = [Convert]::ToInt64(($q -join ''), 16)
    if ($p -lt 0x10000 -or $p -gt 0x7fffffffffff -or ($p % 2) -ne 0) { continue }
    $s = ((& $dev ("peek {0:x} 10" -f $p)) -split "`r?`n")[0]
    $m = [regex]::Match($s, ': ((?:[0-9a-f?]{2} ){16})')
    if (-not $m.Success) { continue }
    $b = $m.Groups[1].Value.Trim() -split ' '
    if ($b -contains '??') { continue }
    $w = @(); for ($k = 0; $k -lt 16; $k += 2) { $w += [Convert]::ToInt32($b[$k + 1] + $b[$k], 16) }
    $z = [Array]::IndexOf($w, 0)
    if ($z -ge 1 -and $z -le 6 -and (($w[0..($z - 1)] | Where-Object { $_ -lt 0x100 }).Count -eq 0)) {
        "+{0:x}: {1:x} -> {2}" -f $i, $p, (($w[0..$z] | ForEach-Object { '{0:x4}' -f $_ }) -join ' ')
    }
}
