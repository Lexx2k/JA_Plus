# Appends input events to a test run that is still going (started with aim.ps1/mission.ps1 -Open
# in the background): the host re-reads the event file every 250 ms and plays events in file
# order. Times are milliseconds from now. Waits until the last one has played and converts new
# captures to PNG.
#   ev.ps1 -Tag m3 -Events @('500 move 80 318', '800 down 80 318', '950 up 80 318', '4000 capture 7 0')
# Extra event kinds in the test build: rdown / rup (right mouse button).
param([string]$Tag, [string[]]$Events, [string]$Exe = 'ja-host-check.exe')
$s = $PSScriptRoot
$p = Get-Process ($Exe -replace '\.exe$', '') -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq "$s\$Exe" } | Select-Object -First 1
if (!$p) { throw 'The test game is not running.' }
$now = [int]((Get-Date) - $p.StartTime).TotalMilliseconds
$last = 0
$lines = foreach ($e in $Events) { $part = $e -split ' ', 2; $last = [Math]::Max($last, [int]$part[0]); "$($now + [int]$part[0]) $($part[1])" }
Add-Content -LiteralPath "$s\$Tag-events.txt" -Value $lines -Encoding ascii
Start-Sleep -Milliseconds ($last + 8000)   # the game clock starts a few seconds after the process
Add-Type -AssemblyName System.Drawing
Get-ChildItem "$s\$Tag-*.bmp" | ForEach-Object {
    $bmp = [Drawing.Bitmap]::FromFile($_.FullName)
    try { $bmp.Save([IO.Path]::ChangeExtension($_.FullName, '.png'), [Drawing.Imaging.ImageFormat]::Png) } finally { $bmp.Dispose() }
    Remove-Item $_.FullName
    [IO.Path]::GetFileNameWithoutExtension($_.Name) + '.png'
}
Select-String -Path "$s\$Tag.log" -Pattern 'fault|xception' | Select-Object -First 3 | ForEach-Object { $_.Line }
