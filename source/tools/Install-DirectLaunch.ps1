[CmdletBinding()]
param(
    [string]$GameDirectory = 'D:\Games\Jagged Alliance'
)

$ErrorActionPreference = 'Stop'
$game = Get-Item -LiteralPath $GameDirectory
if (-not $game.PSIsContainer) {
    throw "The game path must be a directory: $GameDirectory"
}

foreach ($file in 'DOSBOX\DOSBox.exe', 'dosboxja.conf', 'JA.EXE', 'JA1.gog') {
    if (-not (Test-Path -LiteralPath (Join-Path $game.FullName $file) -PathType Leaf)) {
        throw "Required GOG installation file is missing: $file"
    }
}

$saveDirectory = Join-Path $game.FullName 'cloud_saves'
if (-not (Test-Path -LiteralPath $saveDirectory -PathType Container)) {
    New-Item -ItemType Directory -Path $saveDirectory | Out-Null
}

$shortcutPath = Join-Path $game.FullName 'Jagged Alliance.lnk'
$shell = New-Object -ComObject WScript.Shell
$shortcut = $shell.CreateShortcut($shortcutPath)
$shortcut.TargetPath = Join-Path $game.FullName 'DOSBOX\DOSBox.exe'
$shortcut.WorkingDirectory = Join-Path $game.FullName 'DOSBOX'
$shortcut.Arguments = @(
    '-conf "..\dosboxja.conf"'
    '-noconsole'
    '-c "@echo off"'
    '-c "mount C .."'
    '-c "mount C ..\cloud_saves -t overlay"'
    '-c "imgmount D ..\JA1.gog -t iso -fs iso"'
    '-c "C:"'
    '-c "cls"'
    '-c "JA.EXE"'
    '-c "exit"'
) -join ' '
$shortcut.Description = 'Start Jagged Alliance directly'
$iconPath = Join-Path $game.FullName 'gog.ico'
if (Test-Path -LiteralPath $iconPath -PathType Leaf) {
    $shortcut.IconLocation = "$iconPath,0"
}
$shortcut.Save()

Get-Item -LiteralPath $shortcutPath
