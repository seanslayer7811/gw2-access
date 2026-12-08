# Sends one command to the running mod and prints the answer.
# Example: .\tools\dev.ps1 "frames 50"
param([Parameter(Mandatory = $true)][string]$Command)
$pipe = New-Object System.IO.Pipes.NamedPipeClientStream(".", "gw2access", [System.IO.Pipes.PipeDirection]::InOut)
try { $pipe.Connect(5000) } catch { Write-Output "The mod is not running (no pipe)."; exit 1 }
$w = New-Object System.IO.StreamWriter($pipe)
$w.AutoFlush = $true
$w.Write($Command + "`n")
$r = New-Object System.IO.StreamReader($pipe)
$r.ReadToEnd()
$pipe.Dispose()
