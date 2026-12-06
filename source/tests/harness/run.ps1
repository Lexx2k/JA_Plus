# Runs the verification host with a list of scripted input events and saves the captured frames as PNG.
#   run.ps1 -Events @('1900 key 27 0', ...) -Seconds 30 [-Tag name]
param([string[]]$Events, [int]$Seconds = 30, [string]$Tag = 'run')
$s = $PSScriptRoot
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$env:JA_MUTE = '1'
$env:JA_HIDE_DISPLAY = '1'   # never show the game window during tests (user's rule); use capture n 0 or n 2
$env:JA_CD_ROOT = "$root\temp\disc"
$env:JA_SOUND_CFG = "$root\temp\out\sound-native.cfg"
$env:JA_MENU_ART_DIR = "$root\game\data\menu"
$env:JA_WRITE_ROOT = "$s\overlay"
$env:JA_PROBE_EVENTS = "$s\$Tag-events.txt"
$env:JA_CAPTURE_PREFIX = "$s\$Tag"
Remove-Item "$s\$Tag-*.bmp", "$s\$Tag-*.png" -ErrorAction SilentlyContinue
$Events | Set-Content $env:JA_PROBE_EVENTS -Encoding ascii
$p = Start-Process -FilePath "$s\ja-host-check.exe" -WorkingDirectory 'D:\Games\Jagged Alliance' -WindowStyle Hidden -RedirectStandardOutput "$s\$Tag.out" -RedirectStandardError "$s\$Tag.log" -PassThru
if (!$p.WaitForExit($Seconds * 1000)) { $p.Kill(); $p.WaitForExit(); 'stopped after timeout' } else { "exit code $($p.ExitCode)" }
Add-Type -AssemblyName System.Drawing
Get-ChildItem "$s\$Tag-*.bmp" | ForEach-Object {
    $bmp = [Drawing.Bitmap]::FromFile($_.FullName)
    try { $bmp.Save([IO.Path]::ChangeExtension($_.FullName, '.png'), [Drawing.Imaging.ImageFormat]::Png) } finally { $bmp.Dispose() }
    Remove-Item $_.FullName
}
Get-ChildItem "$s\$Tag-*.png" | ForEach-Object { $_.Name }
Select-String -Path "$s\$Tag.log" -Pattern 'fault|xception|Added merc|Editor table' | Select-Object -First 5 | ForEach-Object { $_.Line }
