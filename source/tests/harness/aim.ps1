# Runs a build through "new game" to the A.I.M. screen (merc 0), then the extra events given
# (times relative to arrival at about 126 s), and closes.  aim.ps1 -Exe ja-host-check.exe -Tag t1 -Extra @('2000 down 256 370',...) -Tail 12
param([string]$Exe = 'ja-host-check.exe', [string]$Tag = 'aim', [string[]]$Extra = @('2000 move 256 370','2300 down 256 370','2450 up 256 370','5500 capture 2 0'), [int]$Tail = 9, [switch]$Open)
$ev = @('1900 key 27 0','4200 key 27 0','6700 key 27 0','10000 move 190 102','10200 down 190 102','10350 up 190 102','13000 key 27 0','15000 key 27 0','17000 key 27 0','19000 key 27 0',
'23000 move 318 172','23100 down 318 172','23250 up 318 172','24900 move 318 256','25000 down 318 256','25150 up 318 256','43890 move 314 292','44590 down 314 292','44790 up 314 292','69572 key 49 0','70072 key 50 0','70522 key 13 0','76774 move 318 192','77274 down 318 192','77524 up 318 192','95381 move 392 146','95881 down 392 146','96081 up 392 146','123089 move 354 235','123589 down 354 235','123739 up 354 235','126500 capture 1 0')
$base = 126500
foreach ($e in $Extra) { $p = $e -split ' ', 2; $ev += "$($base + [int]$p[0]) $($p[1])" }
$end = $base + $Tail * 1000
if (!$Open) { $ev += "$end close 0 0" }   # -Open: no close event, so ev.ps1 can append events while the game runs
& "$PSScriptRoot\run.ps1" -Events $ev -Exe $Exe -Seconds ([int]($end / 1000) + 15) -Tag $Tag
