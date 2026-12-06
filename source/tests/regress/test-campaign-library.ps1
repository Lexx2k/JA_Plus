# Exercises the real menu, New Game, Continue and office Alt-S in disposable campaigns.
param([string]$GameFolder = $env:JA_INSTALL, [string]$Exe)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path
if (!$GameFolder) { $GameFolder = (Get-Content "$repo/game/settings.json" -Raw | ConvertFrom-Json).gameFolder }
if (!(Test-Path "$GameFolder/JA.EXE")) { throw 'Supply the installed game directory with -GameFolder.' }
if (!$Exe) { $Exe = "$repo/temp/out/ja-host.exe" }
$work = Join-Path $env:TEMP ('ja-campaign-library-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path "$work/bin","$work/new","$work/old"
Copy-Item -LiteralPath $Exe -Destination "$work/bin/japlus.exe"
Copy-Item -LiteralPath "$repo/game/ADLMIDI.dll" -Destination "$work/bin"
Copy-Item -LiteralPath "$PSScriptRoot/settings.json" -Destination $work
$env:JA_SETTINGS_DIR = $work
$env:JA_DATA_DIR = "$repo/game/data"
$env:JA_CD_ROOT = "$repo/temp/disc"
$env:JA_SOUND_CFG = "$repo/temp/out/sound-native.cfg"
$env:JA_VIRTUAL_CLOCK = '1600'
$env:JA_HIDE_DISPLAY = '1'
$env:JA_MUTE = '1'
$env:JA_REPLAY_INPUT = $null
$env:JA_RECORD_INPUT = $null
$env:JA_PROBE_EVENTS = "$work/events.txt"
function Run-Game($label, $events) {
    $events | Set-Content -LiteralPath $env:JA_PROBE_EVENTS -Encoding ascii
    $log = "$work/$label.log"
    $p = Start-Process "$work/bin/japlus.exe" -WorkingDirectory $GameFolder -WindowStyle Hidden -PassThru -RedirectStandardError $log
    if (!$p.WaitForExit(120000)) { $p.Kill(); throw "Timeout: $log" }
    if ($p.ExitCode -ne 0) { throw "Game failed: $log" }
    Get-Content -LiteralPath $log -Raw
}
$start = Get-Content "$PSScriptRoot/scenarios/campaign.txt" | Where-Object {
    $_ -match '^(\d+) (?!capture)' -and [int]$Matches[1] -le 44790
}
$newGame = $start + @('50000 move 320 230','50300 down 320 230','50500 up 320 230',
    '56000 key 27 0','58000 key 27 0','60000 key 27 0','68000 key 83 1','80000 close 0 0')
$continue = @('1900 key 27 0','4200 key 27 0','6700 key 27 0','10000 move 190 148',
    '10300 down 190 148','10450 up 190 148','33000 close 0 0')
$env:JA_WRITE_ROOT = "$work/new"
$library = "$work/new/saves"
foreach ($game in 1,2) {
    $log = Run-Game "new-$game" $newGame
    $save = "$library/game$game/slot1/office.sav"
    if ($log -notmatch "Office save copied into save slot 1 \(game $game\)" -or !(Test-Path $save)) {
        throw "Expected a new office quicksave for game $game in $library"
    }
    if ($game -eq 1) { $firstMeta = (Get-FileHash "$library/game1/slot1/slot.txt").Hash }
}
if ($firstMeta -ne (Get-FileHash "$library/game1/slot1/slot.txt").Hash) { throw 'Second New Game replaced the first quicksave' }
$null = Run-Game 'continue-newest' $continue
if ((Get-Content "$library/current.txt" -Raw).Trim() -ne '2 1') { throw 'Continue selected the wrong campaign' }

# The previous importer marked migration complete even when it left the tenth office out.
$env:JA_WRITE_ROOT = "$work/old"
$old = "$work/old/saves"
$null = New-Item -ItemType Directory -Path "$old/slot1"
'merged' | Set-Content "$old/slots-merged.txt"
$payload = [IO.File]::ReadAllBytes("$repo/source/tests/saves/combat-1/game0.sav")
for ($i = 0; $i -lt 10; $i++) {
    $payload[0] = 11 + $i
    $file = "$work/old/game$i.sav"
    [IO.File]::WriteAllBytes($file, $payload)
    [IO.File]::SetLastWriteTimeUtc($file, [datetime]::new(2025,1,1,0,0,0,[DateTimeKind]::Utc).AddDays($i))
}
Copy-Item "$work/old/game8.sav" "$old/slot1/office.sav"
'JA_SLOT_2 O 9 19 0 2025 1 9 0 0' | Set-Content "$old/slot1/slot.txt" -Encoding ascii
$lock = [IO.File]::Open("$work/old/game9.sav", 'Open', 'Read', 'None')
try {
    $null = Run-Game 'migration-failed' @('1900 key 27 0','4200 key 27 0','6700 key 27 0','11500 close 0 0')
    if (Test-Path "$old/campaigns-merged.txt") { throw 'Recorded a completed migration after a failed copy' }
} finally { $lock.Dispose() }
$null = Run-Game 'migration-retry' $continue
$offices = @(Get-ChildItem "$old/legacy/slot*/office.sav")
$days = @($offices | ForEach-Object { [IO.File]::ReadAllBytes($_.FullName)[0] } | Sort-Object)
if (($days -join ',') -ne ((11..20) -join ',') -or !(Test-Path "$old/campaigns-merged.txt")) {
    throw "Ten distinct offices were expected: $days ($work)"
}
$latest = ((Get-Content "$old/current.txt" -Raw).Trim() -split ' ')
if ($latest[0] -ne '0' -or [IO.File]::ReadAllBytes("$old/legacy/slot$($latest[1])/office.sav")[0] -ne 20) {
    throw "Continue did not load the newest migrated office: $work"
}
"Two new campaigns, independent quicksaves, Continue and ten-office migration with retry passed: $work"
