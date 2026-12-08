# Prints a frame's memory and the object its message component points to (+0x228).
# Usage: .\tools\framemem.ps1 <frame id> [frame bytes hex, default 2e0] [object bytes hex, default 100]
param([Parameter(Mandatory = $true)][int]$Id, [string]$FrameLen = "2e0", [string]$ObjLen = "100")
$dev = Join-Path $PSScriptRoot "dev.ps1"
$tableLine = (& $dev "peek +28a6dc8 8") -split "`n" | Select-Object -First 1
$bytes = ($tableLine -split ': ')[1].Trim().Substring(0, 23) -split ' '
[array]::Reverse($bytes)
$table = [Convert]::ToInt64(($bytes -join ''), 16)
$slot = "{0:x}" -f ($table + 8 * $Id)
$fl = ((& $dev "peek $slot 8") -split "`n" | Select-Object -First 1)
$fb = ($fl -split ': ')[1].Trim().Substring(0, 23) -split ' '
[array]::Reverse($fb)
$frame = [Convert]::ToInt64(($fb -join ''), 16)
"frame $Id at {0:x}" -f $frame
& $dev ("peek {0:x} $FrameLen" -f $frame)
$ol = ((& $dev ("peek {0:x} 8" -f ($frame + 0x228))) -split "`n" | Select-Object -First 1)
$ob = ($ol -split ': ')[1].Trim().Substring(0, 23) -split ' '
[array]::Reverse($ob)
$obj = [Convert]::ToInt64(($ob -join ''), 16)
"object at +228: {0:x}" -f $obj
& $dev ("peek {0:x} $ObjLen" -f $obj)
