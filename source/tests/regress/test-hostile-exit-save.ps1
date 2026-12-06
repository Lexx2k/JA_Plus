# Compare Alt-X and Settings Quit on the same disposable hostile tactical save.
param(
    [string]$GameFolder = $env:JA_INSTALL,
    [string]$Exe,
    [ValidateSet('alt-x-yes','alt-x-no','settings-cancel','settings-yes','settings-no','settings-failure')]
    [string[]]$Case = @('alt-x-yes','alt-x-no','settings-cancel','settings-yes','settings-no','settings-failure')
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot/../../..").Path
if (!$GameFolder) { $GameFolder = (Get-Content "$repo/game/settings.json" -Raw | ConvertFrom-Json).gameFolder }
if (!$Exe) { $Exe = "$repo/temp/out/ja-host.exe" }
$fixture = "$repo/source/tests/saves/combat-1"
$work = Join-Path $env:TEMP ('ja-hostile-exit-' + [guid]::NewGuid().ToString('N'))
$bin = New-Item -ItemType Directory -Path "$work/bin"
Copy-Item -LiteralPath $Exe -Destination "$bin/japlus.exe"
Copy-Item -LiteralPath "$repo/game/ADLMIDI.dll" -Destination $bin
Copy-Item -LiteralPath "$PSScriptRoot/settings.json" -Destination $work
$env:JA_SETTINGS_DIR = $work
$env:JA_DATA_DIR = "$repo/game/data"
$env:JA_CD_ROOT = "$repo/temp/disc"
$env:JA_SOUND_CFG = "$repo/temp/out/sound-native.cfg"
$env:JA_VIRTUAL_CLOCK = '1600'
$env:JA_HIDE_DISPLAY = '1'
$env:JA_MUTE = '1'
$env:JA_RECORD_INPUT = '0'
$env:JA_REPLAY_INPUT = $null
$env:JA_HOOK_LOG = '1'
$intro = @('1900 key 27 0','4200 key 27 0','6700 key 27 0','10000 move 190 148',
    '10300 down 190 148','10450 up 190 148')
function Slot-Files($folder) {
    Get-ChildItem -LiteralPath $folder -File | Sort-Object Name | ForEach-Object {
        "$($_.Name) $((Get-FileHash -LiteralPath $_.FullName).Hash)"
    }
}

function Check-SettingsFrame([string]$folder,[int]$frame,[bool]$popup) {
    Add-Type -AssemblyName System.Drawing
    $settings = [Drawing.Bitmap]::new("$folder/shot-10.bmp")
    $display = [Drawing.Bitmap]::new("$folder/shot-$frame.bmp")
    try {
        if ($settings.Size -ne $display.Size) { throw "Window size changed: $folder" }
        $inside = 0
        $changed = 0
        # Sample the modal center and the static Settings title and rows around it.
        foreach ($y in 12..155 | Where-Object { $_ % 3 -eq 0 }) {
            foreach ($x in 12..307 | Where-Object { $_ % 4 -eq 0 }) {
                $inPopup = $x -ge 60 -and $x -le 260 -and $y -ge 44 -and $y -le 92
                if (!$inPopup -and $y -ge 30 -and $y -le 123) { continue }
                $px = [int][Math]::Floor(($x+.5) * $settings.Width / 320)
                $py = [int][Math]::Floor(($y+.5) * $settings.Height / 200)
                $different = $settings.GetPixel($px,$py).ToArgb() -ne $display.GetPixel($px,$py).ToArgb()
                if ($inPopup) {
                    $inside++
                    if ($different) { $changed++ }
                } elseif ($different) {
                    throw "Settings behind the popup changed at ($x,$y): $folder/shot-$frame.bmp"
                }
            }
        }
        if (($popup -and $changed -lt $inside/3) -or (!$popup -and $changed -gt 3)) {
            throw "Unexpected popup after comparing $changed of $inside central pixels: $folder/shot-$frame.bmp"
        }
    } finally { $display.Dispose(); $settings.Dispose() }
}

foreach ($run in $Case) {
    $out = "$work/$run"
    $env:JA_WRITE_ROOT = "$out/working"
    $env:JA_SAVE_LIBRARY = "$out/library"
    $env:JA_PROBE_EVENTS = "$out/events.txt"
    $env:JA_CAPTURE_PREFIX = "$out/shot"
    $slot = "$env:JA_SAVE_LIBRARY/game2/slot1"
    $null = New-Item -ItemType Directory -Path $env:JA_WRITE_ROOT,$slot
    foreach ($file in 'quick.sav','DAY.SAV','OFFICE.SAV','replay.rec','sec58.tmp','sec59.tmp') {
        Copy-Item -LiteralPath "$fixture/$file" -Destination $slot
    }
    $save = [IO.File]::ReadAllBytes("$slot/quick.sav")
    $sector = $save[0xa0b2 + 0x99]
    if (!$save[0x751a + $sector * 9 + 1]) { throw 'Fixture requires a hostile sector' }
    $save[0xa0b2 + 0x259] = 0 # No Quick-Save in Combat.
    [IO.File]::WriteAllBytes("$slot/quick.sav",$save)
    "JA_SLOT_2 T 5 1 $sector 2026 12 1 11 20" | Set-Content -LiteralPath "$slot/slot.txt" -Encoding ascii
    'JA_CAMPAIGNS_1' | Set-Content -LiteralPath "$env:JA_SAVE_LIBRARY/campaigns-merged.txt" -Encoding ascii
    $before = @(Slot-Files $slot)
    $original = (Get-FileHash -LiteralPath "$slot/quick.sav").Hash
    $saveOnExit = $run.EndsWith('-yes')
    $writtenSlot = if ($saveOnExit) { "$env:JA_SAVE_LIBRARY/game2/quick2" } else { $slot }
    $expectedCurrent = if ($saveOnExit) { '2 2147483646' } else { '2 1' }
    $secondKey = if ($saveOnExit) {89} else {78}
    if ($run.StartsWith('alt-x')) {
        $events = $intro + @('28000 key 88 1','29000 capture 1 0','30000 key 89 0','31200 capture 2 0',"32500 key $secondKey 0",'45000 close 0 0')
    } else {
        $events = $intro + @('28000 move 426 12','28300 down 426 12','28450 up 426 12',
            '30500 move 394 366','30650 capture 10 1','30800 down 394 366','30950 up 394 366',
            '32500 capture 1 0','32900 capture 11 1')
        if ($run -eq 'settings-cancel') {
            # No returns to Settings. Done (Esc) closes it before tactical Alt-R restores.
            $events += @('34000 key 78 0','37000 capture 12 1','38500 key 27 0','42000 key 82 1',
                '45000 key 89 0','58000 close 0 0')
        } elseif ($run -eq 'settings-failure') {
            # Prevent publication in this disposable library. Saving must fail without leaving the map.
            $null = New-Item -ItemType Directory -Path "$env:JA_SAVE_LIBRARY/sequence.lock"
            $events += @('34000 key 89 0','35500 capture 2 0','35900 capture 12 1','37500 key 89 0','39500 capture 3 0',
                '42000 key 13 0','49000 key 82 1','51500 key 89 0','62000 close 0 0')
        } else {
            # Yes to Quit, then answer Save. Click Continue on the main menu and restore the sector.
            $events += @('34000 key 89 0','35500 capture 2 0','35900 capture 12 1',"37500 key $secondKey 0",
                '47500 capture 3 0','49000 move 190 148','49300 down 190 148','49450 up 190 148',
                '62000 capture 4 0','65000 close 0 0')
        }
    }
    $events | Set-Content -LiteralPath $env:JA_PROBE_EVENTS -Encoding ascii
    $log = "$out/game.log"
    $proc = Start-Process "$bin/japlus.exe" -WorkingDirectory $GameFolder -WindowStyle Hidden -PassThru -RedirectStandardError $log
    if (!$proc.WaitForExit(120000)) { $proc.Kill(); throw "Timed out: $log" }
    $result = Get-Content -LiteralPath $log -Raw
    $restores = [regex]::Matches($result,'Tactical save slot (?:1|2147483646) put in place').Count
    if ($proc.ExitCode -ne 0 -or !$restores) { throw "Tactical save did not load cleanly: $log" }
    if ($run.StartsWith('alt-x')) {
        if ($result -notmatch "Probe event key $secondKey 0 at 325\d+ ms" -or $result -match 'Probe event close') {
            throw "Alt-X did not exit after the second answer: $log"
        }
    } else {
        Check-SettingsFrame $out 11 $true
        Check-SettingsFrame $out 12 ($run -ne 'settings-cancel')
        $menuVisits = if ($run -in 'settings-cancel','settings-failure') {1} else {2}
        if ($restores -ne 2 -or $result -notmatch "Hook HookMenuArt: $menuVisits calls" -or
            $result -notmatch "Hook HookSavesContinue: $menuVisits calls" -or $result -notmatch 'Probe event close' -or
            (Get-Content "$env:JA_SAVE_LIBRARY/current.txt" -Raw).Trim() -ne $expectedCurrent) {
            throw "Unexpected menu, tactical restore, or active campaign: $log"
        }
    }
    $hash = (Get-FileHash -LiteralPath "$writtenSlot/quick.sav").Hash
    $publications = [regex]::Matches($result,'Tactical save copied into save slot 2147483646 \(game 2\)').Count
    if ($saveOnExit) {
        if ((Get-Content "$writtenSlot/slot.txt" -Raw) -notmatch '^JA_SLOT_2 T 6 ' -or $publications -ne 1 -or $hash -eq $original) {
            throw "Expected one new tactical quicksave: $log"
        }
    } elseif ($publications -ne 0 -or (Compare-Object $before @(Slot-Files $slot))) {
        throw "Declining changed the saved slot: $log"
    }
    if ((Compare-Object $before @(Slot-Files $slot)) -or $hash -ne (Get-FileHash -LiteralPath "$env:JA_WRITE_ROOT/quick.sav").Hash) {
        throw "Working quicksave differs from the selected slot: $log"
    }
    "PASS: $run ($out)"
}

# Compare the parchment, question-mark artwork and lettering inside each dialog.
# Outside pixels belong to the tactical map and the moving pointer.
if ($Case -contains 'alt-x-yes' -and $Case -contains 'settings-yes') {
    foreach ($number in 1,2) {
        $alt = [IO.File]::ReadAllBytes("$work/alt-x-yes/shot-$number.bmp")
        $settings = [IO.File]::ReadAllBytes("$work/settings-yes/shot-$number.bmp")
        foreach ($image in @($alt,$settings)) {
            if ([BitConverter]::ToInt32($image,18) -ne 320 -or [BitConverter]::ToInt32($image,22) -ne -200 -or
                [BitConverter]::ToInt16($image,28) -ne 8) { throw 'Expected native 320x200 indexed capture' }
        }
        $altPixels = [BitConverter]::ToInt32($alt,10)
        $settingsPixels = [BitConverter]::ToInt32($settings,10)
        foreach ($y in 43..90) {
            $at = 320*$y + 60
            if ([Convert]::ToBase64String($alt,$altPixels + $at,198) -ne
                [Convert]::ToBase64String($settings,$settingsPixels + $at,198)) {
                throw "Settings and Alt-X dialog $number differ on row $y ($work)"
            }
        }
    }
    'PASS: both Settings prompts match the native Alt-X dialog artwork and text'
}
