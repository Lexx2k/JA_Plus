# Run on Windows after build-and-probe.ps1. Each process gets the same disposable write root.
param([string]$GameFolder = $env:JA_INSTALL)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path
if (!$GameFolder) { $GameFolder = (Get-Content (Join-Path $root 'game/settings.json') -Raw | ConvertFrom-Json).gameFolder }
if (!$GameFolder -or !(Test-Path -LiteralPath (Join-Path $GameFolder 'JA.EXE'))) { throw 'Supply -GameFolder with the original JA installation.' }
$work = Join-Path $env:TEMP ("ja-slot-overwrite-" + [guid]::NewGuid().ToString('N'))
$slot = Join-Path $work 'write/saves/game1/slot1'
$bin = Join-Path $work 'bin'
$null = New-Item -ItemType Directory -Path $slot,$bin
Copy-Item -LiteralPath (Join-Path $root 'temp/out/ja-host.exe') -Destination (Join-Path $bin 'japlus.exe')
Copy-Item -LiteralPath (Join-Path $root 'temp/out/ADLMIDI.dll') -Destination $bin
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'settings.json') -Destination $work
$payload = Join-Path $slot 'office.sav'
$meta = Join-Path $slot 'slot.txt'
Copy-Item -LiteralPath (Join-Path $root 'source/tests/saves/combat-1/game0.sav') -Destination $payload
'JA_SLOT_2 O 7 0 0 2026 12 1 8 0' | Set-Content -LiteralPath $meta -Encoding ascii
'keep' | Set-Content -LiteralPath (Join-Path $slot 'editor.bak')
'JA_CAMPAIGNS_1' | Set-Content -LiteralPath (Join-Path $work 'write/saves/campaigns-merged.txt')
$env:JA_WRITE_ROOT = Join-Path $work 'write'
$env:JA_SETTINGS_DIR = $work
$env:JA_DATA_DIR = Join-Path $root 'game/data'
$env:JA_CD_ROOT = Join-Path $root 'temp/disc'
$env:JA_SOUND_CFG = Join-Path $root 'temp/out/sound-native.cfg'
$env:JA_VIRTUAL_CLOCK = '1600'
$env:JA_HIDE_DISPLAY = '1'
$env:JA_MUTE = '1'
$env:JA_PROBE_EVENTS = Join-Path $work 'events.txt'
# Fill the rotation so the next quicksave replaces the oldest slot.
function Fill-Rotation([string]$kind, [int]$sequence, [int]$day, [int]$sector) {
    $campaign = Split-Path $slot -Parent
    foreach ($number in 2,3) {
        $other = Join-Path $campaign "quick$number"
        Copy-Item -LiteralPath $slot -Destination $other -Recurse
        $next = $sequence + $number - 1
        "JA_SLOT_2 $kind $next $day $sector 2026 12 1 8 0" |
            Set-Content -LiteralPath (Join-Path $other 'slot.txt') -Encoding ascii
    }
}
Fill-Rotation O 7 0 0
function Run-Save([string]$name, [bool]$save, [switch]$Tactical) {
    $events = @('1900 key 27 0','4200 key 27 0','6700 key 27 0','10000 move 190 148',
                '10300 down 190 148','10450 up 190 148')
    $env:JA_CAPTURE_PREFIX = Join-Path $work $name   # <name>-1: the picture before the save, -2: 2.5 s after it
    if ($save) { $events += '31900 capture 1 0','32000 key 83 1','34500 capture 2 0' }
    $events + '43000 close 0 0' | Set-Content -LiteralPath $env:JA_PROBE_EVENTS -Encoding ascii
    $log = Join-Path $work "$name.log"
    $process = Start-Process -FilePath (Join-Path $bin 'japlus.exe') -WorkingDirectory $GameFolder -WindowStyle Hidden -PassThru -RedirectStandardError $log -RedirectStandardOutput (Join-Path $work "$name.out")
    if (!$process.WaitForExit(120000)) { $process.Kill(); throw "Timeout: $log" }
    $lines = Get-Content -LiteralPath $log -Raw
    if ($Tactical) { $restored = $lines -match 'Tactical save slot (?:1|2147483647) put in place' -and $lines -match 'Opened DOS file [^\r\n]*quick.sav' }
    else { $restored = $lines -match 'Office save slot (?:1|2147483647) put in place as slot.sav' -and $lines -match 'Opened DOS file [^\r\n]*slot.sav' }
    if ($process.ExitCode -ne 0 -or !$restored) { throw "Continue failed: $log" }
    return $lines
}
# A failed save says so in the game's message box: its band is dark or lettered where the map or office was.
function Message-Shown([string]$name) {
    Add-Type -AssemblyName System.Drawing
    $a = [Drawing.Bitmap]::new((Join-Path $work "$name-1.bmp")); $b = [Drawing.Bitmap]::new((Join-Path $work "$name-2.bmp"))
    try {
        $changed = 0
        for ($y = 60; $y -lt 84; $y += 2) { for ($x = 70; $x -lt 250; $x += 3) { if ($a.GetPixel($x, $y) -ne $b.GetPixel($x, $y)) { ++$changed } } }
        return $changed -gt 360   # of 720
    } finally { $a.Dispose(); $b.Dispose() }
}
$original = (Get-FileHash $payload).Hash
$originalMeta = (Get-FileHash $meta).Hash
$lock = [IO.File]::Open($payload, 'Open', 'Read', 'Read')
try {
    $result = Run-Save 'locked' $true
    if ($result -notmatch 'could not be copied into (save )?slot 1' -or
        (Get-FileHash $payload).Hash -ne $original -or (Get-FileHash $meta).Hash -ne $originalMeta -or
        !(Test-Path -LiteralPath (Join-Path $work 'write/slot.sav'))) { throw "Failed overwrite not preserved: $work" }
    if (!(Message-Shown 'locked')) { throw "Failed office save shows no message: $work" }
} finally { $lock.Dispose() }
$null = Run-Save 'restart-old' $false
# Simulate a process stopping after moving the live directory aside, before publishing its replacement.
Move-Item -LiteralPath $slot -Destination "$slot.old"
$result = Run-Save 'recover-and-retry' $true
if ($result -notmatch 'Office save copied into save slot 1' -or
    (Get-Content $meta -Raw) -notmatch '^JA_SLOT_2 O (\d+) ' -or [long]$Matches[1] -le 7 -or
    (Get-Content (Join-Path $slot 'editor.bak')) -ne 'keep' -or
    (Test-Path "$slot.old") -or (Test-Path "$slot.new")) { throw "Retry failed: $work" }
$null = Run-Save 'restart-new' $false
# Repeat with a sector companion locked. The tactical metadata and every file in the set must survive.
$env:JA_WRITE_ROOT = Join-Path $work 'tactical'
$slot = Join-Path $env:JA_WRITE_ROOT 'saves/game1/slot1'
$null = New-Item -ItemType Directory -Path $slot
$fixture = Join-Path $root 'source/tests/saves/combat-1'
foreach ($name in 'quick.sav','DAY.SAV','OFFICE.SAV','sec58.tmp','sec59.tmp','replay.rec') {
    Copy-Item -LiteralPath (Join-Path $fixture $name) -Destination $slot
}
'JA_SLOT_2 T 9 1 58 2026 12 1 8 0' | Set-Content -LiteralPath (Join-Path $slot 'slot.txt') -Encoding ascii
'JA_CAMPAIGNS_1' | Set-Content -LiteralPath (Join-Path $env:JA_WRITE_ROOT 'saves/campaigns-merged.txt')
Fill-Rotation T 9 1 58
function SlotHashes { (Get-ChildItem -LiteralPath $slot -File | Sort-Object Name | ForEach-Object { $_.Name + ':' + (Get-FileHash -LiteralPath $_.FullName).Hash }) -join ',' }
$before = SlotHashes
$lock = [IO.File]::Open((Join-Path $slot 'sec58.tmp'), 'Open', 'Read', 'Read')
try {
    $result = Run-Save 'tactical-locked' $true -Tactical
    if ($result -notmatch 'could not be copied into (save )?slot 1' -or (SlotHashes) -ne $before) {
        throw "Failed tactical overwrite changed slot: $work"
    }
    if (!(Message-Shown 'tactical-locked')) { throw "Failed tactical save shows no message: $work" }
} finally { $lock.Dispose() }
$result = Run-Save 'tactical-retry' $true -Tactical
if ($result -notmatch 'Tactical save copied into save slot 1' -or
    (Get-Content (Join-Path $slot 'slot.txt') -Raw) -notmatch '^JA_SLOT_2 T (\d+) ' -or [long]$Matches[1] -le 9) { throw "Tactical retry failed: $work" }
$null = Run-Save 'tactical-reload' $false -Tactical
# The relation block (raises and pending complaints, docs/savegame-format.md) survives loading and saving.
$block = [byte[]](0x4A,0x41,0x52,0x45,0x4C,0x41,0x54,1, 4,0,0,0, 12,1, 40,3)
$saved = Join-Path $slot 'quick.sav'
[IO.File]::WriteAllBytes($saved, [byte[]]([IO.File]::ReadAllBytes($saved) + $block))
$result = Run-Save 'relations' $true -Tactical
if ($result -notmatch 'Tactical save copied into save slot (\d+)' ) { throw "Relation save failed: $work" }
$newest = Get-ChildItem -LiteralPath (Split-Path $slot -Parent) -Directory | Sort-Object { [long]((Get-Content (Join-Path $_.FullName 'slot.txt') -Raw) -split ' ')[2] } | Select-Object -Last 1
$bytes = [IO.File]::ReadAllBytes((Join-Path $newest.FullName 'quick.sav'))
if ($newest.FullName -eq $slot -or (Compare-Object $bytes[-16..-1] $block -SyncWindow 0)) { throw "Relation block lost: $work" }
"Office and tactical overwrite, restart, recovery and retry checks passed: $work"
