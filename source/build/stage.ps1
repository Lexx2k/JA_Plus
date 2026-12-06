# Stages the last build: copies temp\out\ja-host.exe to game\japlus.exe (and ADLMIDI.dll if it differs),
# keeps the link map under temp\out\staged-maps\<sha256>.map and writes the SHA-256 into line 1 of
# temp\out\staged-build.txt. Refuses while the game runs.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$out = Join-Path $root 'temp\out'
$game = Join-Path $root 'game'
if (Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.Name -like 'japlus*' -or $_.Name -like 'ja-host*' }) { throw 'The game is running; close it first.' }
$exe = Join-Path $out 'ja-host.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw "No build: $exe" }
$hash = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
Copy-Item -LiteralPath $exe -Destination (Join-Path $game 'japlus.exe') -Force
$dll = Join-Path $out 'ADLMIDI.dll'
if ((Get-FileHash -LiteralPath $dll).Hash -ne (Get-FileHash -LiteralPath (Join-Path $game 'ADLMIDI.dll')).Hash) { Copy-Item -LiteralPath $dll -Destination $game -Force; 'ADLMIDI.dll updated' }
New-Item -ItemType Directory -Force -Path (Join-Path $out 'staged-maps') | Out-Null
Copy-Item -LiteralPath (Join-Path $out 'ja-host.map') -Destination (Join-Path $out "staged-maps\$hash.map") -Force
$record = Join-Path $out 'staged-build.txt'
$lines = @(if (Test-Path -LiteralPath $record) { Get-Content -LiteralPath $record })
$first = "Windows executable SHA-256 $hash"
if ($lines.Count -gt 0) { $lines[0] = $first } else { $lines = @($first) }
Set-Content -LiteralPath $record -Value $lines -Encoding ascii
"Staged $hash"