# Lists agents with markers: marker context (collection +0x1b8) +0xd8 is a sorted array of 0x28-byte
# entries (+0xe0 pointer, +0xec count): +0 agent id, +0x10 markers ({marker*, type} 16 bytes), +0x1c count.
$dev = Join-Path $PSScriptRoot "dev.ps1"
function Bytes($addr, $len) {
    $r = (& $dev ("peek {0:x} {1:x}" -f $addr, $len)) -split "`r?`n"
    $b = New-Object System.Collections.Generic.List[byte]
    foreach ($l in $r) { $m = [regex]::Match($l, '^[0-9a-f]+ \+[0-9a-f]+: ((?:[0-9a-f?]{2} ){1,16})'); if ($m.Success) { foreach ($h in ($m.Groups[1].Value.Trim() -split ' ')) { $b.Add($(if ($h -eq '??') { 0 } else { [Convert]::ToByte($h, 16) })) } } }
    return , $b.ToArray()
}
$coll = [Convert]::ToInt64([regex]::Match((& $dev ctx), 'collection (\w+)').Groups[1].Value, 16)
$mk = [BitConverter]::ToInt64((Bytes ($coll + 0x1b8) 8), 0)
$h = Bytes ($mk + 0xd8) 0x18
$arr = [BitConverter]::ToInt64($h, 8); $n = [BitConverter]::ToUInt32($h, 0x14)
"marker context {0:x}: {1} agents with markers" -f $mk, $n
$chars = (& $dev chars) -split "`r?`n"
$names = @{}
foreach ($l in ((& $dev "scan 2") -split "`r?`n") + ((& $dev "scan 3") -split "`r?`n")) { $m = [regex]::Match($l, '^(\d+) (.+?) \|'); if ($m.Success) { $names[[int]$m.Groups[1].Value] = $m.Groups[2].Value } }
$e = Bytes $arr (0x28 * $n)
for ($i = 0; $i -lt $n; $i++) {
    $o = 0x28 * $i
    $agent = [BitConverter]::ToUInt32($e, $o); $mp = [BitConverter]::ToInt64($e, $o + 0x10); $mc = [BitConverter]::ToUInt32($e, $o + 0x1c)
    $list = Bytes $mp (0x10 * $mc)
    $desc = @()
    for ($k = 0; $k -lt $mc; $k++) {
        $marker = [BitConverter]::ToInt64($list, 0x10 * $k); $type = [BitConverter]::ToUInt32($list, 0x10 * $k + 8)
        $mb = Bytes $marker 0x80
        $desc += ("marker {0:x} type {1} +20 {2} +24 {3} +64 {4:x}" -f $marker, $type, [BitConverter]::ToInt32($mb, 0x20), [BitConverter]::ToInt32($mb, 0x24), [BitConverter]::ToUInt32($mb, 0x64))
    }
    "agent {0} ({1}): {2}" -f $agent, $names[[int]$agent], ($desc -join '; ')
}
