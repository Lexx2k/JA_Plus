# Scripted run for the tactical checks of the item patch: new game, A.I.M., hire merc 1 (Gary,
# who accepts on day 1 and, with the test overlay from make-overlay.js, carries items 137, 55,
# 136 and 138), pay the helicopter, sleep, then the extra events given (times in ms relative to
# the island map of day 1, which is up about 186 s after the start). Timings of the game are
# not exact, so leave slack.
#   mission.ps1 -Tag m1 -Extra @('2000 down 300 200', '2150 up 300 200', '5000 capture 2 0') -Tail 10
param([string]$Exe = 'ja-host-check.exe', [string]$Tag = 'mission', [string[]]$Extra = @(), [int]$Tail = 5, [switch]$Open)
$hire = @('6000 move 414 372', '6300 down 414 372', '6450 up 414 372',      # next merc
    '7500 move 78 104', '7800 down 78 104', '7950 up 78 104',                 # HIRE
    '16500 down 78 104', '16650 up 78 104',                                   # dismiss his answer
    '20000 move 64 370', '20300 down 64 370', '20450 up 64 370',              # EXIT
    '23500 move 456 200', '23800 down 456 200', '23950 up 456 200',           # helicopter charge: OK
    '29000 move 120 260', '29300 down 120 260', '29450 up 120 260')           # bed
$base = 60000
foreach ($e in $Extra) { $p = $e -split ' ', 2; $hire += "$($base + [int]$p[0]) $($p[1])" }
& "$PSScriptRoot\aim.ps1" -Exe $Exe -Tag $Tag -Extra $hire -Tail ([int]($base / 1000) + $Tail) -Open:$Open
