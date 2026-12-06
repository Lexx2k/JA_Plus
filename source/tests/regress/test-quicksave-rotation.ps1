# Exercise the rolling quicksave set through the native tactical shortcuts.
param([string]$Exe, [string]$GameFolder = $env:JA_INSTALL, [string]$Disc = $env:JA_CD_ROOT)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot/../../..").Path
if (!$GameFolder) { $GameFolder = (Get-Content "$repo/game/settings.json" -Raw | ConvertFrom-Json).gameFolder }
if (!$Disc) { $Disc = "$repo/temp/disc" }
if (!$Exe) { $Exe = "$repo/temp/out/ja-host.exe" }
$work = Join-Path ([IO.Path]::GetTempPath()) ('ja-quick-rotation-' + [guid]::NewGuid().ToString('N'))
$env:JA_WRITE_ROOT = "$work/working"
$env:JA_SAVE_LIBRARY = "$work/library"
$env:JA_SETTINGS_DIR = "$work/settings"
$env:JA_DATA_DIR = "$repo/game/data"
$env:JA_CD_ROOT = $Disc
$env:JA_SOUND_CFG = "$repo/temp/out/sound-native.cfg"
$env:JA_PROBE_EVENTS = "$work/events.txt"
$env:JA_VIRTUAL_CLOCK = '4000'
$env:JA_HIDE_DISPLAY = '1'
$env:JA_MUTE = '1'

$group = "$env:JA_SAVE_LIBRARY/game2"
$legacyQuick = "$group/slot1"
$null = New-Item -ItemType Directory -Path $legacyQuick,$env:JA_WRITE_ROOT,$env:JA_SETTINGS_DIR,"$work/bin" -Force
Copy-Item -LiteralPath $Exe -Destination "$work/bin/japlus.exe"
Copy-Item -LiteralPath "$repo/game/ADLMIDI.dll" -Destination "$work/bin"
Copy-Item -LiteralPath "$PSScriptRoot/settings.json" -Destination $env:JA_SETTINGS_DIR
Copy-Item "$repo/source/tests/saves/combat-1/*" $legacyQuick
$save = [IO.File]::ReadAllBytes("$legacyQuick/quick.sav")
$sector = $save[0xa0b2 + 0x99]
$save[0xa0b2 + 0x259] = 1 # Allow quicksaves in the fixture's hostile sector.
[IO.File]::WriteAllBytes("$legacyQuick/quick.sav", $save)
"JA_SLOT_2 T 5 1 $sector 2026 12 1 11 20" | Set-Content "$legacyQuick/slot.txt" -Encoding ascii
'JA_CAMPAIGNS_1' | Set-Content "$env:JA_SAVE_LIBRARY/campaigns-merged.txt" -Encoding ascii

$intro = @('1900 key 27 0','4200 key 27 0','6700 key 27 0','10000 move 190 148',
    '10300 down 190 148','10450 up 190 148')
function Run-Game([string]$Name, [string[]]$Events) {
    $intro + $Events | Set-Content $env:JA_PROBE_EVENTS -Encoding ascii
    $log = "$work/$Name.log"
    $process = Start-Process "$work/bin/japlus.exe" -WorkingDirectory $GameFolder -WindowStyle Hidden -PassThru -RedirectStandardError $log
    if (!$process.WaitForExit(90000)) { $process.Kill(); throw "Timed out: $log" }
    if ($process.ExitCode) { throw "Game exited with $($process.ExitCode): $log" }
    Get-Content $log -Raw
}

$result = Run-Game 'rotate' @('26000 key 83 1','29000 key 83 1','32000 key 83 1',
    '35000 key 83 1','45000 close 0 0')
$slots = [regex]::Matches($result, 'Tactical save copied into save slot (\d+) \(game 2\)') |
    ForEach-Object { $_.Groups[1].Value }
if (($slots -join ',') -ne '2147483646,2147483647,1,2147483646') { throw "Wrong rotation: $work" }
foreach ($entry in @(@('slot1',8),@('quick2',9),@('quick3',7))) {
    $folder, $sequence = $entry
    if ((Get-Content "$group/$folder/slot.txt" -Raw) -notmatch "^JA_SLOT_2 T $sequence ") {
        throw "Wrong saved revision in ${folder}: $work"
    }
}

# Continue starts from the newer manual save. Quick Load must still choose
# the most recent quicksave, and the next Quick Save must replace the oldest.
Copy-Item "$group/slot1" "$group/slot2" -Recurse
"JA_SLOT_2 T 10 1 $sector 2026 12 1 11 22" | Set-Content "$group/slot2/slot.txt" -Encoding ascii
'10' | Set-Content "$env:JA_SAVE_LIBRARY/sequence.txt" -Encoding ascii
'10 2 2' | Set-Content "$env:JA_SAVE_LIBRARY/latest.txt" -Encoding ascii
$manualHash = (Get-FileHash "$group/slot2/quick.sav").Hash
$result = Run-Game 'restart' @('26000 key 82 1','28700 key 89 0','34000 key 83 1','39000 close 0 0')
if ($result -notmatch '(?s)Tactical save slot 2 put in place.*Tactical save slot 2147483646 put in place.*Tactical save copied into save slot 2147483647 \(game 2\)') {
    throw "Quick Load or rotation after restart failed: $work"
}
if ((Get-FileHash "$group/slot2/quick.sav").Hash -ne $manualHash) { throw "Manual save changed: $work" }
# Restore a predictable starting frame for the picker. Keep Continue on the
# manual save, then use the Load list to select the second-oldest quicksave.
Copy-Item "$repo/source/tests/saves/combat-1/quick.sav" "$group/slot2/quick.sav" -Force
'11 2 2 10' | Set-Content "$env:JA_SAVE_LIBRARY/latest.txt" -Encoding ascii
$result = Run-Game 'picker' @('30000 key 123 0','32000 key 35 0','32700 key 38 0','33400 key 13 0','45000 close 0 0')
if ($result -notmatch '(?s)Tactical save slot 2 put in place.*Tactical save slot 2147483646 put in place') {
    throw "Selecting an older quicksave in the Load list failed: $work"
}
"PASS: three-slot rotation, Quick Load, and older quicksave selection ($work)"
