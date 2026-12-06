# Record Continue and Alt-S, then play the recording against a different disposable live history.
param([string]$GameFolder = $env:JA_INSTALL, [string]$Exe,
      [ValidateSet('Explicit','Separate','Installed')][string]$Layout = 'Explicit')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path
if (!$GameFolder) { $GameFolder = (Get-Content (Join-Path $root 'game/settings.json') -Raw | ConvertFrom-Json).gameFolder }
if (!(Test-Path -LiteralPath (Join-Path $GameFolder 'JA.EXE'))) { throw 'Supply -GameFolder with the original JA installation.' }
if (!$Exe) { $Exe = Join-Path $root 'temp/out/ja-host.exe' }
$work = Join-Path $env:TEMP ('ja-replay-' + [guid]::NewGuid().ToString('N'))
$live = Join-Path $work 'live'
$bin = Join-Path $work 'bin'
$library = Join-Path $live 'saves'
if ($Layout -eq 'Separate') { $library = Join-Path $work 'library' }
if ($Layout -eq 'Installed') { $library = Join-Path $bin 'saves'; $live = Join-Path $library 'working' }
# An installed upgrade starts from the former nested library. It must migrate before recording.
$initialLibrary = if ($Layout -eq 'Installed') { Join-Path $library 'saves' } else { $library }
$slot = Join-Path $initialLibrary 'game7/slot1'
$legacy = Join-Path $initialLibrary 'legacy/slot13'
$null = New-Item -ItemType Directory -Force -Path $bin,$slot,$legacy,$live
Copy-Item -LiteralPath $Exe -Destination (Join-Path $bin 'japlus.exe')
Copy-Item -LiteralPath (Join-Path $root 'game/ADLMIDI.dll') -Destination $bin
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'settings.json') -Destination $work
$fixture = Join-Path $root 'source/tests/saves/combat-1'
foreach ($name in 'quick.sav','DAY.SAV','OFFICE.SAV','sec58.tmp','sec59.tmp','replay.rec') {
    Copy-Item -LiteralPath (Join-Path $fixture $name) -Destination $slot
}
$loose = if ($Layout -eq 'Installed') { $library } else { $live }
Copy-Item -LiteralPath (Join-Path $fixture 'sec59.tmp') -Destination $loose
if ($Layout -eq 'Installed') {
    '{"replayFixture":true}' | Set-Content -LiteralPath (Join-Path $library 'ja-settings.json') -Encoding ascii
    '{"alreadyInWorking":true}' | Set-Content -LiteralPath (Join-Path $live 'ja-settings.json') -Encoding ascii
    '2' | Set-Content -LiteralPath (Join-Path $library 'ja-zoom.txt') -Encoding ascii
}
Copy-Item -LiteralPath (Join-Path $fixture 'game0.sav') -Destination (Join-Path $legacy 'office.sav')
'JA_SLOT_2 O 1 1 0 2026 12 1 7 0' | Set-Content -LiteralPath (Join-Path $legacy 'slot.txt') -Encoding ascii
'JA_SLOT_2 T 9 1 58 2026 12 1 8 0' | Set-Content -LiteralPath (Join-Path $slot 'slot.txt') -Encoding ascii
$olderQuick = Join-Path $initialLibrary 'game7/quick2'
Copy-Item -LiteralPath $slot -Destination $olderQuick -Recurse
'JA_SLOT_2 T 8 1 58 2026 12 1 7 59' | Set-Content -LiteralPath (Join-Path $olderQuick 'slot.txt') -Encoding ascii
'JA_CAMPAIGNS_1' | Set-Content -LiteralPath (Join-Path $initialLibrary 'campaigns-merged.txt') -Encoding ascii
'7 1' | Set-Content -LiteralPath (Join-Path $initialLibrary 'current.txt') -Encoding ascii
'9' | Set-Content -LiteralPath (Join-Path $initialLibrary 'sequence.txt') -Encoding ascii
'11' | Set-Content -LiteralPath (Join-Path $initialLibrary 'campaign-id.txt') -Encoding ascii
'JA_CAMPAIGN_1 2026 11 28 17 42' | Set-Content -LiteralPath (Join-Path $initialLibrary 'game7/campaign.txt') -Encoding ascii
'my notes' | Set-Content -LiteralPath (Join-Path $library 'personal.txt') -Encoding ascii
'my notes' | Set-Content -LiteralPath (Join-Path $initialLibrary 'game7/personal.txt') -Encoding ascii
$slot = Join-Path $library 'game7/slot1'
$legacy = Join-Path $library 'legacy/slot13'
$env:JA_WRITE_ROOT = if ($Layout -ne 'Installed') { $live }
$env:JA_SAVE_LIBRARY = if ($Layout -eq 'Separate') { $library }
$env:JA_SETTINGS_DIR = $work
$env:JA_DATA_DIR = Join-Path $root 'game/data'
$env:JA_CD_ROOT = Join-Path $root 'temp/disc'
$env:JA_SOUND_CFG = Join-Path $root 'temp/out/sound-native.cfg'
$env:JA_VIRTUAL_CLOCK = '1600'
$env:JA_HIDE_DISPLAY = '1'
$env:JA_MUTE = '1'
$env:JA_PROBE_EVENTS = Join-Path $work 'events.txt'
$trace = Join-Path $work 'session.input'
function Inventory([string]$folder) {
    (Get-ChildItem -LiteralPath $folder -Recurse -Force | Sort-Object FullName | ForEach-Object {
        $relative = $_.FullName.Substring($folder.Length)
        if ($_.PSIsContainer) { "D $relative" } else { "F $relative $((Get-FileHash -LiteralPath $_.FullName).Hash)" }
    }) -join "`n"
}
function Run-Game([string]$name) {
    $log = Join-Path $work "$name.log"
    $proc = Start-Process -FilePath (Join-Path $bin 'japlus.exe') -WorkingDirectory $GameFolder -WindowStyle Hidden -PassThru -RedirectStandardError $log -RedirectStandardOutput (Join-Path $work "$name.out")
    if (!$proc.WaitForExit(120000)) { $proc.Kill(); throw "Timeout: $log" }
    $script:gameExit = $proc.ExitCode
    Get-Content -LiteralPath $log -Raw
}
$env:JA_RECORD_INPUT = $trace
$env:JA_REPLAY_INPUT = $null
@('1900 key 27 0','4200 key 27 0','6700 key 27 0','10000 move 190 148',
  '10300 down 190 148','10450 up 190 148','32000 key 83 1','43000 close 0 0') |
    Set-Content -LiteralPath $env:JA_PROBE_EVENTS -Encoding ascii
$record = Run-Game 'normal'
if ($gameExit -ne 0 -or $record -notmatch 'Tactical save copied into save slot 2147483647' -or
    (Get-Content -LiteralPath (Join-Path $slot '../quick3/slot.txt') -Raw) -notmatch '^JA_SLOT_2 T 10 ') { throw "Normal Continue/save failed: $work" }
$snapshot = "$trace.saves"
foreach ($name in 'saves/personal.txt','saves/game7/personal.txt','saves/working') {
    if (Test-Path -LiteralPath (Join-Path $snapshot $name)) { throw "Unrelated library file or directory captured: $name" }
}
if ($Layout -eq 'Installed' -and (
    (Get-Content -LiteralPath (Join-Path $snapshot 'ja-settings.json') -Raw) -notmatch 'alreadyInWorking' -or
    (Get-Content -LiteralPath (Join-Path $snapshot 'ja-zoom.txt') -Raw).Trim() -ne '2' -or
    !(Test-Path -LiteralPath (Join-Path $library 'sec59.tmp')))) { throw "Old working file provision failed: $work" }
$recordedQuick = Get-Item -LiteralPath (Join-Path $snapshot 'saves/game7/slot1/quick.sav')
$recordedQuick.IsReadOnly = $true
$originalSnapshot = Inventory $snapshot
'JA_SLOT_2 T 41 1 58 2026 12 1 8 0' | Set-Content -LiteralPath (Join-Path $slot 'slot.txt') -Encoding ascii
Copy-Item -LiteralPath (Join-Path $fixture 'quick.sav') -Destination (Join-Path $live 'quick.sav') -Force
$settingsPath = Join-Path $work 'settings.json'
$settings = Get-Content -LiteralPath $settingsPath -Raw | ConvertFrom-Json
$settings | Add-Member -NotePropertyName 'liveOnlyValue' -NotePropertyValue 17
$settings | ConvertTo-Json | Set-Content -LiteralPath $settingsPath -Encoding ascii
$liveSettingsHash = (Get-FileHash -LiteralPath $settingsPath).Hash
$originalLive = Inventory $live
$originalLibrary = Inventory $library
$env:JA_RECORD_INPUT = $null
$env:JA_REPLAY_INPUT = $trace
'48000 close 0 0' | Set-Content -LiteralPath $env:JA_PROBE_EVENTS -Encoding ascii
$replay = Run-Game 'playback'
if ((Inventory $live) -cne $originalLive) { throw "Playback changed the live save tree: $work" }
if ((Inventory $library) -cne $originalLibrary) { throw "Playback changed the live library: $work" }
if ((Get-FileHash -LiteralPath $settingsPath).Hash -ne $liveSettingsHash) { throw "Playback changed the live settings: $work" }
if ((Inventory $snapshot) -cne $originalSnapshot) { throw "Playback changed the recorded snapshot: $work" }
$playRoot = @(Get-ChildItem -LiteralPath $work -Directory | Where-Object Name -Like 'session.input.saves.replay-*')
if ($gameExit -ne 0 -or $playRoot.Count -ne 1 -or $replay -notmatch 'Tactical save slot 1 put in place' -or
    $replay -notmatch 'Tactical save copied into save slot 2147483647' -or
    (Get-Content -LiteralPath (Join-Path $playRoot[0].FullName 'saves/game7/quick3/slot.txt') -Raw) -notmatch '^JA_SLOT_2 T 10 ') {
    throw "Replay did not Continue/save from the recorded slot: $work"
}
foreach ($name in 'sec59.tmp','saves/game7/quick2/slot.txt','saves/game7/quick2/quick.sav','saves/game7/slot1/sec58.tmp','saves/game7/slot1/sec59.tmp',
                  'saves/legacy/slot13/office.sav','saves/legacy/slot13/slot.txt',
                  'saves/campaigns-merged.txt','saves/current.txt','saves/sequence.txt',
                  'saves/campaign-id.txt','saves/game7/campaign.txt') {
    if (!(Test-Path -LiteralPath (Join-Path $snapshot $name))) { throw "Missing snapshot entry $name in $work" }
}
foreach ($name in 'saves/campaign-id.txt','saves/game7/campaign.txt') {
    if ((Get-FileHash -LiteralPath (Join-Path $snapshot $name)).Hash -ne
        (Get-FileHash -LiteralPath (Join-Path $playRoot[0].FullName $name)).Hash) { throw "Campaign metadata changed in playback: $name" }
}
if (!(Get-Item -LiteralPath $recordedQuick.FullName).IsReadOnly -or
    (Get-FileHash -LiteralPath (Join-Path $playRoot[0].FullName 'saves/legacy/slot13/office.sav')).Hash -ne
    (Get-FileHash -LiteralPath (Join-Path $legacy 'office.sav')).Hash) { throw "Read-only snapshot or second campaign changed: $work" }
$generated = Join-Path $playRoot[0].FullName 'EDT/NEWPROF.EDT'
if (!(Test-Path -LiteralPath $generated) -or $replay -notmatch [regex]::Escape("Opened DOS file $generated") -or
    (Get-Content -LiteralPath (Join-Path $playRoot[0].FullName 'settings.json') -Raw) -match 'liveOnlyValue') {
    throw "Replay settings or generated roster came from the live session: $work"
}
# A trace reached through a junction into the live folder must put its workspace elsewhere.
$overlapTree = if ($Layout -eq 'Explicit') { $live } else { $library }
$traceFolder = Join-Path $overlapTree 'trace'
$alias = Join-Path $work 'trace-alias'
$scratch = Join-Path $work 'scratch'
$null = New-Item -ItemType Directory -Path $traceFolder,$scratch
$null = New-Item -ItemType Junction -Path $alias -Target $traceFolder
'JA_INPUT_TRACE_1' | Set-Content -LiteralPath (Join-Path $traceFolder 'empty.input') -Encoding ascii
$env:JA_REPLAY_INPUT = Join-Path $alias 'empty.input'
$env:JA_REPLAY_START_SAVES = $snapshot
if ($Layout -eq 'Separate') {
    # First-generation captured snapshots had only loose saves and an empty completion marker.
    $old = New-Item -ItemType Directory -Path (Join-Path $traceFolder 'empty.input.saves')
    Copy-Item -LiteralPath (Join-Path $fixture 'quick.sav') -Destination $old.FullName
    $null = New-Item -ItemType File -Path (Join-Path $old.FullName 'snapshot.complete')
    $env:JA_REPLAY_START_SAVES = $null
} elseif ($Layout -eq 'Installed') {
    $env:JA_REPLAY_START_SAVES = $library
}
$env:TEMP = $scratch
$beforeOverlap = Inventory $overlapTree
'7000 close 0 0' | Set-Content -LiteralPath $env:JA_PROBE_EVENTS -Encoding ascii
$overlap = Run-Game 'junction'
if ($gameExit -ne 0 -or (Inventory $overlapTree) -cne $beforeOverlap -or
    $overlap -notmatch [regex]::Escape("to $scratch\ja-input.replay-")) { throw "Overlapping trace wrote inside live storage: $work" }
$private = @(Get-ChildItem -LiteralPath $scratch -Directory -Filter 'ja-input.replay-*')
if ($private.Count -ne 1 -or ($Layout -ne 'Explicit' -and !(Test-Path -LiteralPath (Join-Path $private[0].FullName 'quick.sav')))) {
    throw "Replay did not restore the supplied starting saves: $work"
}
if ($Layout -eq 'Installed' -and !(Test-Path -LiteralPath (Join-Path $private[0].FullName 'saves/game7/slot1/quick.sav'))) {
    throw "Legacy trace did not restore the supplied installed campaign library: $work"
}
"$Layout layout passed normal saving, nested campaign playback, read-only snapshot and overlap isolation: $work"
