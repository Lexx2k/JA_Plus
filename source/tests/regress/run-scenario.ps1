# Runs one regression scenario on the virtual clock (source\host\host-clock.h) and keeps its frame
# captures, so that two builds, or two runs of one build, can be compared byte for byte
# (compare-runs.ps1).
#
#   run-scenario.ps1 -Scenario combat [-Exe <ja-host.exe>] [-Out <folder>] [-Step 10]
#
# A scenario is scenarios\<name>.txt: probe events as the host reads them (JA_PROBE_EVENTS:
# "<ms> key|move|down|up|rdown|rup|capture|close <a> <b>"), times in virtual milliseconds. A first
# line "# save <folder>" names a save set under source\tests\saves that is copied into the run's
# own write folder first. The run ends with the scenario's "close" event; a run that is not over
# after -TimeoutSeconds of real time is stopped and reported.
param(
    [Parameter(Mandatory)][string]$Scenario,
    [string]$Exe,
    [string]$Out,
    [int]$Step = 1600,   # virtual nanoseconds per checkpoint; 0: the real clock
    [int]$TimeoutSeconds = 600,
    [switch]$NoWindows   # leave out the window captures of a "# windows" scenario (the unpatched llasm build has no zoom)
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
if (-not $Exe) { $Exe = Join-Path $root 'temp\out\ja-host.exe' }
if (-not $Out) { $Out = Join-Path $root "temp\regress\$Scenario" }
$Out = [IO.Path]::GetFullPath($Out)   # the game runs in the game folder: relative paths would point there
$Exe = [IO.Path]::GetFullPath($Exe)
$events = Join-Path $PSScriptRoot "scenarios\$Scenario.txt"
if (-not (Test-Path -LiteralPath $events)) { throw "No scenario $events" }

if (Test-Path -LiteralPath $Out) { Remove-Item -LiteralPath $Out -Recurse -Force }
$writeRoot = Join-Path $Out 'write'
New-Item -ItemType Directory -Force -Path $writeRoot | Out-Null
$first = Get-Content -LiteralPath $events -TotalCount 1
if ($first -match '^#\s*save\s+(\S+)') {
    Copy-Item -Path (Join-Path $root "source\tests\saves\$($Matches[1])\*") -Destination $writeRoot
}
# The scenarios' own settings.json (gameplay features on, a 640 x 400 window), a copy per run.
$settingsDir = Join-Path $Out 'settings'
New-Item -ItemType Directory -Force -Path $settingsDir | Out-Null
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'settings.json') -Destination $settingsDir
# In a scenario with a line "# windows", every capture of the game's picture ("capture N 0") also
# captures the window as the host composes it (zoom, tracer, floating portraits) as frame N+500.
$windows = -not $NoWindows -and [bool](Select-String -LiteralPath $events -Pattern '^#\s*windows\b' -Quiet)
Get-Content -LiteralPath $events | Where-Object { $_ -notmatch '^\s*(#|$)' } | ForEach-Object {
    $_
    if ($windows -and $_ -match '^(\d+) capture (\d+) 0\s*$') { "$($Matches[1]) capture $([int]$Matches[2] + 500) 1" }
} | Set-Content -LiteralPath (Join-Path $Out 'events.txt') -Encoding ascii

if ($Step -gt 0) { $env:JA_VIRTUAL_CLOCK = "$Step" } else { Remove-Item Env:JA_VIRTUAL_CLOCK -ErrorAction SilentlyContinue }   # -Step 0: real clock
$env:JA_MUTE = '1'
$env:JA_HOOK_LOG = '1'   # hook call counts at the end of game.log (host-hook.h)
$env:JA_HIDE_DISPLAY = '1'   # never show the game window in tests
$env:JA_CD_ROOT = Join-Path $root 'temp\disc'
$env:JA_SOUND_CFG = Join-Path $root 'temp\out\sound-native.cfg'
$env:JA_MENU_ART_DIR = Join-Path $root 'game\data\menu'
$env:JA_DATA_DIR = Join-Path $root 'game\data'
$env:JA_SETTINGS_DIR = $settingsDir
$env:JA_WRITE_ROOT = $writeRoot
$env:JA_PROBE_EVENTS = Join-Path $Out 'events.txt'
$env:JA_CAPTURE_PREFIX = Join-Path $Out 'frame'
# Lines "# env NAME=value" set a test switch of the host for this run (e.g. JA_GROUP_TEST_TURNS=1).
$scenarioEnv = @(Select-String -LiteralPath $events -Pattern '^#\s*env\s+(JA_\w+)=(\S*)' | ForEach-Object { $_.Matches[0] })
foreach ($m in $scenarioEnv) { Set-Item -Path "Env:$($m.Groups[1].Value)" -Value $m.Groups[2].Value }
# A copy of the exe (and its DLLs) per run: the launcher puts temporary copies of itself next to the
# exe, which collide when several runs start at once.
$bin = Join-Path $Out 'bin'
New-Item -ItemType Directory -Force -Path $bin | Out-Null
Copy-Item -LiteralPath $Exe -Destination $bin
Get-ChildItem -LiteralPath (Split-Path -Parent $Exe) -Filter '*.dll' | Copy-Item -Destination $bin
$runExe = Join-Path $bin (Split-Path -Leaf $Exe)
$started = Get-Date
$p = Start-Process -FilePath $runExe -WorkingDirectory 'D:\Games\Jagged Alliance' -WindowStyle Hidden -PassThru `
    -RedirectStandardOutput (Join-Path $Out 'game.out') -RedirectStandardError (Join-Path $Out 'game.log')
if (!$p.WaitForExit($TimeoutSeconds * 1000)) { $p.Kill(); $p.WaitForExit(); $result = "stopped after $TimeoutSeconds s" }
else { $result = "exit code $($p.ExitCode)" }
$seconds = [math]::Round(((Get-Date) - $started).TotalSeconds, 1)
Remove-Item Env:JA_VIRTUAL_CLOCK, Env:JA_DATA_DIR, Env:JA_SETTINGS_DIR, Env:JA_WRITE_ROOT, Env:JA_PROBE_EVENTS, Env:JA_CAPTURE_PREFIX -ErrorAction SilentlyContinue
foreach ($m in $scenarioEnv) { Remove-Item -Path "Env:$($m.Groups[1].Value)" -ErrorAction SilentlyContinue }

$frames = Get-ChildItem -LiteralPath $Out -Filter 'frame-*.bmp' | Sort-Object { [int]($_.BaseName -replace '\D', '') }
$lines = $frames | ForEach-Object { "$($_.Name) $((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash)" }
$lines | Set-Content -LiteralPath (Join-Path $Out 'frames.txt') -Encoding ascii
"$Scenario`: $result after $seconds s real time, $($frames.Count) frames -> $Out"
Select-String -LiteralPath (Join-Path $Out 'game.log') -Pattern 'fault|xception|^Hook ' | Select-Object -First 5 | ForEach-Object { "  $($_.Line)" }
