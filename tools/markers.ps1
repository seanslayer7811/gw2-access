# Dumps the marker context's markers (collection +0x1b8, array at +0x160, count at +0x16c):
# a few dwords and the floats at +0x6c for each. One memory read per marker.
param([int]$Max = 200)
$dev = Join-Path $PSScriptRoot "dev.ps1"
function Bytes($addr, $len) {
    $r = (& $dev ("peek {0:x} {1:x}" -f $addr, $len)) -split "`r?`n"
    $b = New-Object System.Collections.Generic.List[byte]
    foreach ($l in $r) { $m = [regex]::Match($l, '^[0-9a-f]+ \+[0-9a-f]+: ((?:[0-9a-f?]{2} ){1,16})'); if ($m.Success) { foreach ($h in ($m.Groups[1].Value.Trim() -split ' ')) { $b.Add($(if ($h -eq '??') { 0 } else { [Convert]::ToByte($h, 16) })) } } }
    return , $b.ToArray()
}
$coll = [Convert]::ToInt64([regex]::Match((& $dev ctx), 'collection (\w+)').Groups[1].Value, 16)
$mk = [BitConverter]::ToInt64((Bytes ($coll + 0x1b8) 8), 0)
$hdr = Bytes ($mk + 0x160) 16
$arr = [BitConverter]::ToInt64($hdr, 0)
$n = [BitConverter]::ToUInt32($hdr, 12)
"marker context {0:x}, {1} markers" -f $mk, $n
$ptrs = Bytes $arr (8 * $n)
for ($i = 0; $i -lt [Math]::Min($n, $Max); $i++) {
    $m = [BitConverter]::ToInt64($ptrs, 8 * $i)
    $b = Bytes $m 0xa0
    "{0,2} {1:x}  +20 {2,4} +24 {3,4} +28 {4:x8} +2c {5:x8} +30 {6:x} +38 {7,4} +3c {8} +50 {9} +58 {10:x} +64 {11,3:x}  pos {12,8:F0} {13,8:F0} {14,8:F0}" -f $i, $m,
        [BitConverter]::ToInt32($b, 0x20), [BitConverter]::ToInt32($b, 0x24), [BitConverter]::ToUInt32($b, 0x28), [BitConverter]::ToUInt32($b, 0x2c),
        [BitConverter]::ToInt64($b, 0x30), [BitConverter]::ToInt32($b, 0x38), [BitConverter]::ToInt32($b, 0x3c), [BitConverter]::ToInt32($b, 0x50),
        [BitConverter]::ToInt64($b, 0x58), [BitConverter]::ToUInt32($b, 0x64),
        [BitConverter]::ToSingle($b, 0x6c), [BitConverter]::ToSingle($b, 0x70), [BitConverter]::ToSingle($b, 0x74)
}
