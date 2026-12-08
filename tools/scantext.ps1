# Scans memory at an address (following pointers one level) for wide-character text.
# Usage: .\tools\scantext.ps1 <hex addr> [hex length, default b08] [depth 0|1]
param([Parameter(Mandatory = $true)][string]$Addr, [string]$Len = "b08", [int]$Depth = 1)
$dev = Join-Path $PSScriptRoot "dev.ps1"
function Bytes($a, $l) {
    $r = (& $dev ("peek {0:x} {1}" -f $a, $l)) -split "`r?`n"
    $b = @()
    foreach ($x in $r) { $m = [regex]::Match($x, '^[0-9a-f]+ \+[0-9a-f]+: ((?:[0-9a-f?]{2} ){1,16})'); if ($m.Success) { $b += ($m.Groups[1].Value.Trim() -split ' ') } }
    return , $b
}
function WText($b) {
    $s = ""
    for ($k = 0; $k + 1 -lt $b.Count; $k += 2) {
        if ($b[$k] -eq '??') { break }
        $c = [Convert]::ToInt32($b[$k + 1] + $b[$k], 16)
        if ($c -eq 0) { break }
        if ($c -lt 0x20 -or $c -gt 0x2fff) { return "" }
        $s += [char]$c
    }
    return $s
}
function Scan($a, $l, $d, $path) {
    $b = Bytes $a $l
    for ($i = 0; $i + 8 -le $b.Count; $i += 8) {
        $q = $b[$i..($i + 7)]; [array]::Reverse($q)
        if ($q -contains '??') { continue }
        $p = [Convert]::ToInt64(($q -join ''), 16)
        if ($p -lt 0x10000 -or $p -gt 0x7fffffffffff -or ($p % 2) -ne 0) { continue }
        $t = WText (Bytes $p 40)
        if ($t.Length -ge 3) { "{0}+{1:x}: {2}" -f $path, $i, $t }
        elseif ($d -gt 0 -and ($p % 8) -eq 0) { Scan $p "100" ($d - 1) ("{0}+{1:x}->" -f $path, $i) }
    }
}
Scan ([Convert]::ToInt64($Addr, 16)) $Len $Depth ""
