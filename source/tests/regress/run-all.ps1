# Runs every scenario (or the ones named) at once into <Out>\<scenario>, and when -Baseline is
# given compares each with <Baseline>\<scenario>. Exit code 1 when a frame differs.
#   run-all.ps1 -Out temp\regress\after [-Baseline temp\regress\before] [-Exe ...] [-Scenarios combat,campaign]
param(
    [Parameter(Mandatory)][string]$Out,
    [string]$Baseline,
    [string]$Exe,
    [string[]]$Scenarios
)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
if (-not $Scenarios) { $Scenarios = Get-ChildItem -LiteralPath (Join-Path $here 'scenarios') -Filter '*.txt' | ForEach-Object BaseName }
$Out = [IO.Path]::GetFullPath($Out)
$jobs = foreach ($scenario in $Scenarios) {
    Start-Job -ArgumentList $here, $scenario, $Out, $Exe {
        param($here, $scenario, $out, $exe)
        $arguments = @('-NoProfile', '-File', (Join-Path $here 'run-scenario.ps1'), '-Scenario', $scenario, '-Out', (Join-Path $out $scenario))
        if ($exe) { $arguments += @('-Exe', $exe) }
        pwsh @arguments | Select-Object -First 1
    }
}
$jobs | Wait-Job | Receive-Job
$jobs | Remove-Job
if (-not $Baseline) { return }
$failed = 0
foreach ($scenario in $Scenarios) {
    $result = pwsh -NoProfile -File (Join-Path $here 'compare-runs.ps1') (Join-Path $Baseline $scenario) (Join-Path $Out $scenario)
    if ($LASTEXITCODE -ne 0) { ++$failed; "$scenario`: DIFFERS"; $result | Where-Object { $_ -notmatch 'identical$' } | ForEach-Object { "  $_" } }
    else { "$scenario`: $($result | Select-Object -Last 1)" }
}
if ($failed) { exit 1 }
