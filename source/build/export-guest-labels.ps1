# Exports to C every label of the game's listing that a host C file names in a GUEST_LABEL(...)
# line (source\host\host-hook.h): appends "global _gl_<label>" and "_gl_<label> equ <label>" to
# ja.asm. Run by build-and-probe.ps1 after the patches. A label that the listing does not have
# stops the build. -NamesOnly only returns the labels (build-and-probe.ps1 keys its ja.obj cache on them).
param(
    [string]$Assembly = (Join-Path $PSScriptRoot '..\..\temp\out\ja.asm'),
    [string]$HostDir = (Join-Path $PSScriptRoot '..\host'),
    [switch]$NamesOnly
)
$ErrorActionPreference = 'Stop'
$labels = Get-ChildItem -LiteralPath $HostDir -Filter '*.c' |
    Select-String -Pattern '^\s*GUEST_LABEL\(\s*(loc_[0-9A-Fa-f]+)\s*\)' |
    ForEach-Object { $_.Matches[0].Groups[1].Value } | Sort-Object -Unique
if ($NamesOnly) { return $labels }
if (-not $labels) { return }
$listing = Split-Path -Parent $Assembly
$text = [IO.File]::ReadAllText((Join-Path $listing 'seg01.inc')) + [IO.File]::ReadAllText((Join-Path $listing 'seg02.inc')) +
        [IO.File]::ReadAllText($Assembly)
# one pass over the listing for every label it defines (a regex per label took minutes on 20 MB)
$defined = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
foreach ($match in [regex]::Matches($text, '(?m)^(loc_[0-9A-Fa-f]+)\s*:')) { [void]$defined.Add($match.Groups[1].Value) }
$lines = foreach ($label in $labels) {
    if (-not $defined.Contains($label)) { throw "export-guest-labels: $label is not a label of the listing" }
    "global _gl_$label"
    "_gl_$label equ $label"
}
Add-Content -LiteralPath $Assembly -Encoding ascii -Value (@('; labels for host C files (export-guest-labels.ps1)') + $lines)
"Exported $($labels.Count) labels to C"
