# Compares the frame captures of two runs of run-scenario.ps1 byte for byte; for frames that
# differ it counts the differing bytes of the picture data. Exit code 0 when all are identical.
#   compare-runs.ps1 <folder A> <folder B>
param([Parameter(Mandatory)][string]$A, [Parameter(Mandatory)][string]$B)
$names = @(Get-ChildItem -LiteralPath $A -Filter 'frame-*.bmp') + @(Get-ChildItem -LiteralPath $B -Filter 'frame-*.bmp') |
    ForEach-Object Name | Sort-Object -Unique { [int]($_ -replace '\D', '') }
$different = 0
foreach ($name in $names) {
    $fa = Join-Path $A $name; $fb = Join-Path $B $name
    if (-not (Test-Path -LiteralPath $fa) -or -not (Test-Path -LiteralPath $fb)) { "$name missing in one run"; ++$different; continue }
    $x = [IO.File]::ReadAllBytes($fa); $y = [IO.File]::ReadAllBytes($fb)
    if ($x.Length -ne $y.Length) { "$name sizes differ ($($x.Length) / $($y.Length))"; ++$different; continue }
    $count = 0
    for ($i = 0; $i -lt $x.Length; ++$i) { if ($x[$i] -ne $y[$i]) { ++$count } }
    if ($count) { "$name differs in $count of $($x.Length) bytes"; ++$different } else { "$name identical" }
}
if ($different) { "$different of $($names.Count) frames differ"; exit 1 }
"all $($names.Count) frames identical"
