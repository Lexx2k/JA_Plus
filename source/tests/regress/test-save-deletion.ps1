# Drive the office and tactical Save/Load pickers on disposable campaigns.
param([string]$GameFolder = $env:JA_INSTALL, [string]$Exe)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path
if (!$GameFolder) { $GameFolder = (Get-Content "$repo/game/settings.json" -Raw | ConvertFrom-Json).gameFolder }
if (!(Test-Path -LiteralPath (Join-Path $GameFolder 'JA.EXE'))) { throw 'Supply the installed game directory with -GameFolder.' }
if (!$Exe) { $Exe = "$repo/temp/out/ja-host.exe" }
$work = Join-Path $env:TEMP ('ja-save-delete-' + [guid]::NewGuid().ToString('N'))
$bin = "$work/bin"
$library = "$work/campaigns"
$working = "$work/working"
$null = New-Item -ItemType Directory -Path $bin,$library,$working
Copy-Item -LiteralPath $Exe -Destination "$bin/japlus.exe"
Copy-Item -LiteralPath "$repo/game/ADLMIDI.dll" -Destination $bin
Copy-Item -LiteralPath "$PSScriptRoot/settings.json" -Destination $work
$env:JA_WRITE_ROOT = $working
$env:JA_SAVE_LIBRARY = $library
$env:JA_SETTINGS_DIR = $work
$env:JA_DATA_DIR = "$repo/game/data"
$env:JA_CD_ROOT = "$repo/temp/disc"
$env:JA_SOUND_CFG = "$repo/temp/out/sound-native.cfg"
$env:JA_VIRTUAL_CLOCK = '1600'
$env:JA_HIDE_DISPLAY = '1'
$env:JA_MUTE = '1'
$env:JA_REPLAY_INPUT = $null
$env:JA_RECORD_INPUT = '0'
$env:JA_PROBE_EVENTS = "$work/events.txt"
$env:JA_CAPTURE_PREFIX = "$work/cancel"
$native = @('quick.sav','DAY.SAV','OFFICE.SAV','sec58.tmp','sec59.tmp','replay.rec')
$fixture = "$repo/source/tests/saves/combat-1"
function Add-Slot([int]$game,[int]$slot,[int]$sequence) {
    $folder = New-Item -ItemType Directory -Path "$library/game$game/slot$slot" -Force
    foreach ($file in $native) { Copy-Item -LiteralPath "$fixture/$file" -Destination $folder.FullName }
    "JA_SLOT_2 T $sequence 1 58 2026 12 $game 8 0" | Set-Content -LiteralPath "$folder/slot.txt" -Encoding ascii
}
function Files([string]$folder) {
    (Get-ChildItem -LiteralPath $folder -Recurse -File | Sort-Object FullName | ForEach-Object {
        "$($_.FullName.Substring($folder.Length)) $((Get-FileHash -LiteralPath $_.FullName).Hash)"
    }) -join "`n"
}
function WorkingFiles {
    (($native + 'player-note.txt') | ForEach-Object { "$_ $((Get-FileHash -LiteralPath "$working/$_").Hash)" }) -join "`n"
}
function Run-Game([string]$label,[string[]]$events) {
    $events | Set-Content -LiteralPath $env:JA_PROBE_EVENTS -Encoding ascii
    $log = "$work/$label.log"
    $proc = Start-Process -FilePath "$bin/japlus.exe" -WorkingDirectory $GameFolder -WindowStyle Hidden -PassThru -RedirectStandardError $log
    if (!$proc.WaitForExit(120000)) { $proc.Kill(); throw "Timeout: $log" }
    if ($proc.ExitCode -ne 0) { throw "Game exited with $($proc.ExitCode): $log" }
    Get-Content -LiteralPath $log -Raw
}
$continue = @('1900 key 27 0','4200 key 27 0','6700 key 27 0','10000 move 190 148',
              '10300 down 190 148','10450 up 190 148')
function Picker([string]$name,[int[]]$keys,[int]$loadedSlot,[switch]$Groups) {
    $events = $continue + '30000 key 123 0'  # F12 opens Load from the running campaign.
    if ($Groups) { $events += '31100 key 8 0' }
    $time = 32000
    for ($i = 0; $i -lt $keys.Count; ++$i) {
        $events += "$time key $($keys[$i]) 0"
        if ($name -eq 'cancel' -and $i -in 0,1,2,6,7,8) {
            # The campaign and individual prompts must each visibly open before testing default No.
            $frame = switch ($i) { 0 {1} 1 {2} 2 {6} 6 {3} 7 {4} 8 {7} }
            $events += "$($time + 350) capture $frame 1"
        }
        $time += 700
    }
    $events += "$($time + 1800) close 0 0"
    $log = Run-Game $name $events
    if ($log -notmatch "Tactical save slot $loadedSlot put in place") { throw "Wrong Continue target: $work/$name.log" }
}
function Check([bool]$ok,[string]$message) { if (!$ok) { throw "$message ($work)" } }

function Test-Overwrite([string]$kind) {
    $out = "$work/overwrite-$kind"
    $library = "$out/library"
    $working = "$out/working"
    $null = New-Item -ItemType Directory -Path $library,$working
    $env:JA_SAVE_LIBRARY = $library
    $env:JA_WRITE_ROOT = $working
    Add-Slot 1 2 20
    if ($kind -eq 'Office') {
        $quick = New-Item -ItemType Directory -Path "$library/game1/slot1"
        Copy-Item -LiteralPath "$fixture/game0.sav" -Destination "$quick/office.sav"
        'JA_SLOT_2 O 30 0 0 2026 12 1 8 0' | Set-Content -LiteralPath "$quick/slot.txt" -Encoding ascii
        # The office cabinet has Save on its upper drawer, Load on its lower drawer.
        $open = @('27000 capture 3 1','30000 move 394 100','30300 down 394 100','30500 up 394 100')
    } else {
        Add-Slot 1 1 30
        $open = @('28000 move 426 12','28300 down 426 12','28500 up 426 12',
            '30000 move 96 366','30300 down 96 366','30500 up 96 366')
    }
    'JA_CAMPAIGN_1 2026 11 28 08 15' | Set-Content "$library/game1/campaign.txt" -Encoding ascii
    'JA_CAMPAIGNS_1' | Set-Content "$library/campaigns-merged.txt" -Encoding ascii
    '30' | Set-Content "$library/sequence.txt"
    $target = "$library/game1/slot2"
    $before = Files $target
    $quickBefore = Files "$library/game1/slot1"
    foreach ($answer in 'no','yes') {
        $env:JA_CAPTURE_PREFIX = "$out/$answer"
        $events = $continue + $open + @('32500 capture 6 1','33500 key 50 0','35000 capture 1 1')
        if ($answer -eq 'no') {
            # Bare Enter keeps the existing save. The other test cases also exercise Escape.
            $events += @('36500 key 13 0','38000 capture 2 1','39000 key 27 0','41200 capture 4 1')
            if ($kind -eq 'Office') {
                $events += (Click-At 42000 394 144) + '43000 capture 7 1' + (Click-At 44000 396 366) + '45500 capture 8 1'
            }
        } elseif ($kind -eq 'Tactical') {
            $events += @('36500 move 452 198','36900 down 452 198','37100 up 452 198')
        } else {
            $events += '36500 key 89 0'
        }
        $log = Run-Game "overwrite-$kind-$answer" ($events + '48000 close 0 0')
        Check ($log -match "$kind save slot 1 put in place") "Wrong $kind Continue target"
        Check ((Files "$library/game1/slot1") -eq $quickBefore) "Overwriting a manual $kind save changed Quick"
        if ($answer -eq 'no') {
            Check ((Files $target) -eq $before -and $log -notmatch 'save copied into save slot') "Cancel replaced the $kind save"
        } else {
            $type = $kind.Substring(0,1)
            $payload = if ($kind -eq 'Office') {'office.sav'} else {'quick.sav'}
            Check ((Files $target) -ne $before -and (Get-Content "$target/slot.txt" -Raw) -match "^JA_SLOT_2 $type 31 " -and
                   (Get-Content "$library/current.txt" -Raw).Trim() -eq '1 2' -and (Test-Path -LiteralPath "$target/$payload") -and
                   [regex]::Matches($log,"$kind save copied into save slot 2 \(game 1\)").Count -eq 1) "Failed to confirm exactly one $kind overwrite"
        }
    }
}

# Mouse coordinates in probe events are twice the native 320x200 layout.
function Click-At([int]$time,[int]$x,[int]$y) {
    "$time move $x $y"
    "$($time + 200) down $x $y"
    "$($time + 400) up $x $y"
}
function Test-SettingsPickerReturn {
    $out = "$work/settings-return"
    $library = "$out/library"
    $env:JA_SAVE_LIBRARY = $library
    $env:JA_WRITE_ROOT = "$out/working"
    $env:JA_CAPTURE_PREFIX = "$out/return"
    $null = New-Item -ItemType Directory -Path $library,$env:JA_WRITE_ROOT
    Add-Slot 1 1 20
    Add-Slot 1 2 12
    'JA_CAMPAIGNS_1' | Set-Content "$library/campaigns-merged.txt" -Encoding ascii
    '20' | Set-Content "$library/sequence.txt"
    $quick = Files "$library/game1/slot1"
    $manual = Files "$library/game1/slot2"
    # The direct F11/F12 pickers return to the tactical view on dismissal.
    $events = $continue + @('26000 capture 1 1','27000 key 122 0','28000 capture 2 1','29000 key 27 0',
        '30100 capture 3 1','31000 key 123 0','32000 capture 4 1')
    $events += (Click-At 33000 396 366) + '34500 capture 5 1'
    # Scroll the Game tab to the last settings. After every dismissal, put the pointer on the
    # same visible row so the captures can compare its highlight, row labels and scroll thumb.
    $events += (Click-At 35500 426 12) + @('36700 move 50 125','37300 capture 6 1',
        '38000 key 34 0','38400 key 34 0','38900 move 50 125','39500 capture 7 1')
    $events += (Click-At 40700 96 366) + @('41800 capture 8 1','42500 key 27 0','43600 move 50 125','44300 capture 9 1')
    $events += (Click-At 45500 96 366) + (Click-At 46900 320 366) + @('48000 move 50 125','48700 capture 10 1')
    $events += (Click-At 49900 244 366) + (Click-At 51300 396 366) + @('52500 move 50 125','53100 capture 11 1')
    # A non-default tab has its own field values and help text. Exercise both picker buttons again.
    $events += (Click-At 54300 248 68) + @('55300 move 50 125','56000 capture 12 1')
    $events += (Click-At 57000 96 366) + @('58200 key 27 0','59400 move 50 125','60000 capture 13 1')
    $events += (Click-At 61100 244 366) + '62100 capture 14 1' + (Click-At 63300 396 366) + @('64400 move 50 125','65000 capture 15 1')
    # Complete a new save from Settings. F12 and a real load of it prove that control returned to the map.
    $events += (Click-At 66300 96 366) + @('67500 key 36 0','68000 key 13 0','72100 capture 16 1',
        '73500 key 123 0','74800 key 36 0','75200 key 13 0','85500 close 0 0')
    $log = Run-Game 'settings-picker-return' $events
    $pic = "$out/return"
    foreach ($frame in 3,5,16) {
        Check-CaptureColors "$pic-1.bmp" "$pic-$frame.bmp" (4..28) (18..90) 'Direct picker cancellation or successful Settings save did not return to the map'
    }
    foreach ($frame in 9,10,11) {
        Check-CaptureColors "$pic-7.bmp" "$pic-$frame.bmp" (11..305) (27..148) 'Settings changed its Game tab or scroll position' 0
    }
    foreach ($frame in 13,15) {
        Check-CaptureColors "$pic-12.bmp" "$pic-$frame.bmp" (11..305) (27..148) 'Settings changed its Combat tab after cancellation' 0
    }
    Check-CaptureColors "$pic-2.bmp" "$pic-8.bmp" (125..193) (10..22) 'Direct F11 and Settings Save did not open the same picker' 0
    Check-CaptureColors "$pic-4.bmp" "$pic-14.bmp" (125..193) (10..22) 'Direct F12 and Settings Load did not open the same picker' 0
    Check ((Get-FileHash "$pic-6.bmp").Hash -ne (Get-FileHash "$pic-7.bmp").Hash -and
           (Files "$library/game1/slot1") -eq $quick -and (Files "$library/game1/slot2") -eq $manual -and
           [regex]::Matches($log,'Tactical save copied into save slot').Count -eq 1 -and
           $log -match 'Tactical save copied into save slot 3 \(game 1\)' -and $log -match 'Tactical save slot 3 put in place' -and
           (Get-Content "$library/sequence.txt" -Raw).Trim() -eq '21') 'Cancelled pickers or the successful Settings save changed the wrong slot'
}
function Test-LoadMouse {
    $out = "$work/load-mouse"
    $library = "$out/library"
    $env:JA_WRITE_ROOT = "$out/working"
    $env:JA_SAVE_LIBRARY = $library
    $null = New-Item -ItemType Directory -Path $library,$env:JA_WRITE_ROOT
    Add-Slot 1 1 110
    Add-Slot 2 2 90
    Add-Slot 2 3 80
    $office = New-Item -ItemType Directory -Path "$library/game2/slot1" -Force
    Copy-Item -LiteralPath "$fixture/game0.sav" -Destination "$office/office.sav"
    'JA_SLOT_2 O 70 0 0 2026 12 2 8 0' | Set-Content "$office/slot.txt" -Encoding ascii
    Add-Slot 3 1 40
    'JA_CAMPAIGN_1 2026 11 19 14 35' | Set-Content "$library/game2/campaign.txt" -Encoding ascii
    'JA_CAMPAIGNS_1' | Set-Content "$library/campaigns-merged.txt" -Encoding ascii
    '110' | Set-Content "$library/sequence.txt"
    $protectedA = Files "$library/game1"
    $protectedC = Files "$library/game3"
    $target = "$library/game2"
    $initial = Files $target
    $selectGroup = $continue + '30000 key 123 0' + (Click-At 30400 96 366) + (Click-At 31300 160 150) + '32500 move 160 194'
    $selectSlot = $selectGroup + (Click-At 33500 96 366) + (Click-At 35500 160 150) + '36600 move 160 194'
    $env:JA_CAPTURE_PREFIX = "$out/open-load"
    $load = Run-Game 'mouse-open-load' ($selectSlot + '37300 capture 1 1' + (Click-At 38000 246 366) + '51000 close 0 0')
    Check ((Get-Content "$library/current.txt" -Raw).Trim() -eq '2 3' -and $load -match 'Tactical save slot 3 put in place' -and
           (Files $target) -eq $initial) 'OPEN/LOAD did not restore the separately selected campaign and save'
    # Start on game 1, browse game 2 and load it using a double-click on its campaign name.
    $env:JA_CAPTURE_PREFIX = "$out/active"
    $events = $continue + '30000 key 123 0' + (Click-At 31300 96 366) + '32500 capture 1 1'
    # Two rapid clicks on distinct rows only select. Then double-click game 2 to open it.
    $events += @('33000 move 160 194','33040 down 160 194','33100 up 160 194',
        '33180 move 160 150','33220 down 160 150','33290 up 160 150','33800 capture 2 1',
        '34400 down 160 150','34470 up 160 150','34600 down 160 150','34670 up 160 150','35500 capture 3 1')
    $events += (Click-At 36500 160 150) + (Click-At 38000 246 366)
    # Game 2 is older than game 1. GAMES must highlight it, and OPEN must return to its three slots.
    $events += '51000 key 123 0','52000 capture 4 1'
    $events += (Click-At 53000 96 366) + '54000 capture 5 1' + (Click-At 55000 96 366)
    $events += (Click-At 56300 160 194) + (Click-At 57500 246 366)
    # Its quickslot is an actual office save. Use the office filing cabinet to restore its tactical slot.
    $events += (Click-At 73000 394 144) + '74500 capture 6 1' + (Click-At 75000 160 150) + (Click-At 76300 246 366)
    # Browse game 1 without loading it. Cancel and reopen from tactical Settings, then load game 2's slot 2.
    $events += '90000 key 123 0'
    $events += (Click-At 91200 96 366) + (Click-At 92300 160 106) + (Click-At 93400 96 366) + '94400 capture 7 1'
    $events += (Click-At 95500 396 366) + (Click-At 98200 426 12) + (Click-At 100000 244 366) + '101000 capture 8 1'
    $events += (Click-At 102000 160 106) + (Click-At 103500 246 366) + '116000 close 0 0'
    $history = Run-Game 'active-campaign-load' $events
    $restored = [regex]::Matches($history,'(Tactical|Office) save slot (\d+) put in place') | ForEach-Object {"$($_.Groups[1].Value) $($_.Groups[2].Value)"}
    Check (($restored -join ',') -eq 'Tactical 1,Tactical 3,Office 1,Tactical 3,Tactical 2' -and
           (Get-Content "$library/current.txt" -Raw).Trim() -eq '2 2') 'In-game Load lost its active campaign, double-click failed, or browsing switched campaigns'
    Check-CaptureColors "$out/active-1.bmp" "$out/active-2.bmp" (12..150) (27..36) 'Two rapid clicks on distinct campaigns opened one' 0
    foreach ($frame in 4,6,8) {
        Check-CaptureColors "$out/active-3.bmp" "$out/active-$frame.bmp" (12..150) (27..36) 'In-game Load opened the wrong campaign page' 0
    }
    $quick = Files "$target/slot1"
    $manual = Files "$target/slot2"
    foreach ($scope in 'save','campaign') {
        $selection = if ($scope -eq 'save') {$selectSlot} else {$selectGroup}
        $unchanged = Files $target
        $env:JA_CAPTURE_PREFIX = "$out/$scope-pending"
        $null = Run-Game "mouse-$scope-pending" ($selection + (Click-At 38000 546 366) + '39500 capture 1 1' + '41000 close 0 0')
        Check ((Files $target) -eq $unchanged) "Opening the $scope confirmation changed saved files"
        foreach ($answer in 'no','yes') {
            $env:JA_CAPTURE_PREFIX = "$out/$scope-$answer"
            $events = $selection + '37400 capture 1 1' + (Click-At 38000 546 366) + '39500 capture 2 1'
            # NO and OK are the stock two buttons in the original guest popup.
            $x = if ($answer -eq 'yes') {452} else {320}
            $null = Run-Game "mouse-$scope-$answer" ($events + (Click-At 41000 $x 198) + '44000 capture 3 1' + '46000 close 0 0')
            if ($answer -eq 'no') {
                Check ((Files $target) -eq $unchanged) "Delete $scope wrote to disk before explicit OK"
                Check-PickerBackground "$out/$scope-no-1.bmp" "$out/$scope-no-2.bmp" "$out/$scope-no-3.bmp"
            } elseif ($scope -eq 'save') {
                Check (!(Test-Path "$target/slot3") -and (Files "$target/slot1") -eq $quick -and
                       (Files "$target/slot2") -eq $manual) 'DELETE changed a crossed or unselected save'
            } else {
                Check (!(Test-Path $target)) 'DELETE failed to remove the selected campaign'
            }
            Check ((Files "$library/game1") -eq $protectedA -and (Files "$library/game3") -eq $protectedC) 'DELETE changed a crossed or unselected campaign'
        }
    }
}
# The same native question panel is used over two different scene palettes.
# Compare the parchment and question-mark picture, excluding the surrounding scene and text.
function Check-CaptureColors([string]$firstPath,[string]$secondPath,[int[]]$xs,[int[]]$ys,[string]$description,[double]$tolerance = 12) {
    Add-Type -AssemblyName System.Drawing
    $firstImage = [Drawing.Bitmap]::new($firstPath)
    try {
        $secondImage = [Drawing.Bitmap]::new($secondPath)
        try {
            [long]$difference = 0
            $samples = 0
            foreach ($y in $ys) {
                foreach ($x in $xs) {
                    $a = $firstImage.GetPixel([int][Math]::Floor(($x+.5)*$firstImage.Width/320),
                        [int][Math]::Floor(($y+.5)*$firstImage.Height/200))
                    $b = $secondImage.GetPixel([int][Math]::Floor(($x+.5)*$secondImage.Width/320),
                        [int][Math]::Floor(($y+.5)*$secondImage.Height/200))
                    $difference += [Math]::Abs([int]$a.R - $b.R) + [Math]::Abs([int]$a.G - $b.G) + [Math]::Abs([int]$a.B - $b.B)
                    $samples += 3
                }
            }
            $errorPerChannel = $difference / $samples
            Check ($errorPerChannel -le $tolerance) "$description (mean RGB channel error $errorPerChannel / 255)"
        } finally { $secondImage.Dispose() }
    } finally { $firstImage.Dispose() }
}

function Check-PickerBackground([string]$before,[string]$popup,[string]$after) {
    # The native panel occupies y=36..116. Compare the full header and footer of the underlying picker.
    $ys = @(3..34) + @(125..193)
    Check-CaptureColors $before $popup (8..311) $ys 'The original popup hid the picker behind it'
    Check-CaptureColors $before $after (8..311) $ys 'Cancel did not restore the picker'
}

# Open the actual office and Settings save controls on distinct disposable libraries.
Test-Overwrite 'Tactical'
Test-Overwrite 'Office'
Test-SettingsPickerReturn
Test-LoadMouse
foreach ($kind in 'Office','Tactical') {
    $panel = "$work/overwrite-$kind"
    Check-PickerBackground "$panel/no-6.bmp" "$panel/no-1.bmp" "$panel/no-2.bmp"
}
Check-CaptureColors "$work/overwrite-Office/no-1.bmp" "$work/overwrite-Tactical/no-1.bmp" (66..119) (50..90) 'Office and tactical confirmation artwork differ'
Check-CaptureColors "$work/overwrite-Office/no-3.bmp" "$work/overwrite-Office/no-4.bmp" (2..45) (120..153) 'Office scene palette changed after dismissal'
Check-CaptureColors "$work/overwrite-Office/no-3.bmp" "$work/overwrite-Office/no-8.bmp" (2..45) (120..153) 'Office Load cancellation closed the filing cabinet scene'
$env:JA_SAVE_LIBRARY = $library
$env:JA_WRITE_ROOT = $working
$env:JA_CAPTURE_PREFIX = "$work/cancel"

Add-Slot 1 1 20
Add-Slot 1 2 30
Add-Slot 1 3 10
Add-Slot 2 1 8
Add-Slot 2 2 7
'JA_CAMPAIGN_1 2026 11 28 08 15' | Set-Content -LiteralPath "$library/game1/campaign.txt" -Encoding ascii
'JA_CAMPAIGN_1 2026 12 01 14 30' | Set-Content -LiteralPath "$library/game2/campaign.txt" -Encoding ascii
'JA_CAMPAIGNS_1' | Set-Content -LiteralPath "$library/campaigns-merged.txt"
'30' | Set-Content -LiteralPath "$library/sequence.txt"
'30 1 2' | Set-Content -LiteralPath "$library/latest.txt"
'1 2' | Set-Content -LiteralPath "$library/current.txt"
'Keep this file.' | Set-Content -LiteralPath "$working/player-note.txt"
$null = Run-Game 'control-continue' ($continue + '33000 close 0 0')
$expectedLoose = WorkingFiles
$a = Files "$library/game1"
$b = Files "$library/game2"

# Home, Del, Enter tests the default No. Repeat with Escape on both campaign and individual rows.
Picker 'cancel' @(36,46,13,46,27,13,36,46,13,46,27,27,27) 2 -Groups
Check ((Get-FileHash "$work/cancel-1.bmp").Hash -ne (Get-FileHash "$work/cancel-2.bmp").Hash -and
       (Get-FileHash "$work/cancel-3.bmp").Hash -ne (Get-FileHash "$work/cancel-4.bmp").Hash) 'A deletion confirmation failed to appear'
Check ((Files "$library/game1") -eq $a -and (Files "$library/game2") -eq $b) 'Cancel changed a campaign'
Check ((WorkingFiles) -eq $expectedLoose) 'Cancel changed working files'
Check-PickerBackground "$work/cancel-1.bmp" "$work/cancel-2.bmp" "$work/cancel-6.bmp"
Check-PickerBackground "$work/cancel-3.bmp" "$work/cancel-4.bmp" "$work/cancel-7.bmp"

# Groups and saves are ordered newest first: A/manual2, A/quick1, A/manual3, B/quick1, B/manual2.
$quickA = Files "$library/game1/slot1"
$thirdA = Files "$library/game1/slot3"
Picker 'delete-manual' @(36,46,89) 2
Check (!(Test-Path -LiteralPath "$library/game1/slot2") -and (Files "$library/game1/slot1") -eq $quickA -and
       (Files "$library/game1/slot3") -eq $thirdA -and (Files "$library/game2") -eq $b) 'Manual deletion changed the wrong scope'
Check ((WorkingFiles) -eq $expectedLoose) 'Manual deletion changed working files'
Picker 'delete-quick' @(36,46,89) 1
Check (!(Test-Path -LiteralPath "$library/game1/slot1") -and (Files "$library/game1/slot3") -eq $thirdA -and
       (Files "$library/game2") -eq $b) 'Quick deletion changed the wrong scope'
Check ((WorkingFiles) -eq $expectedLoose) 'Quick deletion changed working files'

# Select the second campaign, cross the first, then use the bottom DELETE button.
$log = Run-Game 'delete-other-campaign' ($continue + @('30000 key 123 0','31100 key 8 0','32000 move 160 150',
    '32300 down 160 150','32450 up 160 150','32600 move 160 106','32700 move 546 366',
    '32800 down 546 366','33000 up 546 366','33400 capture 5 1','33800 move 452 198',
    '34100 down 452 198','34300 up 452 198','36800 close 0 0'))
Check ($log -match 'Tactical save slot 3 put in place' -and !(Test-Path -LiteralPath "$library/game2") -and
       (Files "$library/game1/slot3") -eq $thirdA) 'Delete button did not remove exactly the second campaign'
Check ((WorkingFiles) -eq $expectedLoose) 'Campaign deletion changed working files'

# A single remaining campaign opens at its slots. Backspace reaches the campaign list.
Picker 'delete-last-campaign' @(8,36,46,89) 3
Check (!(Test-Path -LiteralPath "$library/game1") -and (WorkingFiles) -eq $expectedLoose) 'Last campaign deletion changed working files or failed'
$empty = Run-Game 'restart-empty' ($continue + '30000 close 0 0')
Check ($empty -notmatch '(Tactical|Office) save slot [0-9]+ put in place' -and
       $empty -notmatch 'Opened DOS file [^\r\n]*[\\/]quick\.sav as' -and
       !(Get-ChildItem -LiteralPath $library -Directory | Where-Object Name -Match '^game\d+$')) 'Continue resurrected a deleted campaign from loose files'

# A fresh campaign after the empty restart must still save and load from the menu.
$start = Get-Content "$PSScriptRoot/scenarios/campaign.txt" | Where-Object {
    $_ -match '^(\d+) (?!capture)' -and [int]$Matches[1] -le 44790
}
$new = Run-Game 'new-after-deletion' ($start + @('50000 move 320 230','50300 down 320 230','50500 up 320 230',
    '56000 key 27 0','58000 key 27 0','60000 key 27 0','68000 key 83 1','80000 close 0 0'))
Check ($new -match 'Office save copied into save slot 1 \(game ([0-9]+)\)') 'Could not save a new campaign after deleting all saves'
$fresh = [int]$Matches[1]
Check ($fresh -gt 2 -and (Test-Path -LiteralPath "$library/game$fresh/slot1/office.sav")) 'New campaign reused a deleted ID or failed to publish'
$restored = Run-Game 'continue-fresh' ($continue + '30000 close 0 0')
Check ($restored -match 'Office save slot 1 put in place' -and (Get-Content "$library/current.txt" -Raw).Trim() -eq "$fresh 1") 'Continue did not load the fresh campaign'
# Delete the currently loaded campaign through the office Load button and save again in that session.
$env:JA_CAPTURE_PREFIX = "$work/office-delete"
$sameSession = Run-Game 'delete-running-office-and-save' ($continue + @('35000 move 394 144','35300 down 394 144',
    '35500 up 394 144','36800 capture 1 1','37500 key 46 0','38500 capture 2 1',
    '39500 key 78 0','40500 capture 3 1','41500 key 8 0','42500 capture 4 1',
    '43500 key 46 0','44500 capture 5 1','45500 key 78 0','46500 capture 6 1',
    '47500 key 46 0','48500 key 89 0','49500 capture 7 1',
    '50100 move 96 366','50300 down 96 366','50500 up 96 366','50800 capture 8 1',
    '51200 move 546 366','51400 down 546 366','51600 up 546 366','52000 capture 9 1',
    '52500 key 13 0','53000 key 46 0','53500 capture 10 1','54000 key 27 0','56500 key 83 1','61500 close 0 0'))
Check-PickerBackground "$work/office-delete-1.bmp" "$work/office-delete-2.bmp" "$work/office-delete-3.bmp"
Check-PickerBackground "$work/office-delete-4.bmp" "$work/office-delete-5.bmp" "$work/office-delete-6.bmp"
Check-CaptureColors "$work/office-delete-2.bmp" "$work/cancel-4.bmp" (66..119) (50..90) 'Office delete prompt uses different artwork colors'
foreach ($frame in 8..10) {
    Check-CaptureColors "$work/office-delete-7.bmp" "$work/office-delete-$frame.bmp" (20..295) (22..160) 'An action on the empty library opened a dialog or left the picker'
}
Check ($sameSession -match 'Office save copied into save slot 1 \(game ([0-9]+)\)') 'Could not save after deleting the currently loaded campaign'
$replacement = [int]$Matches[1]
Check ($replacement -gt $fresh -and !(Test-Path -LiteralPath "$library/game$fresh") -and
       (Test-Path -LiteralPath "$library/game$replacement/slot1/office.sav")) 'Saving the ongoing campaign reused its deleted group'
"Tactical and office overwrites, deletion, cancellation, restart, empty library and new saves passed: $work"
