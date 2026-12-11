# The game's input poll loc_678E8 rests for a moment when a loop only waits for input (host part:
# HookInputPoll in host-delay.c, which describes it; docs\game-delays.md).
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
$entry = "`nloc_678E8:`npush ebx`n"
if ([regex]::Matches($source, [regex]::Escape($entry)).Count -ne 1) { throw 'Idle poll patch expected one match for the entry of loc_678E8' }
$source = $source.Replace($entry, "`nloc_678E8:`nHOST_HOOK HookInputPoll`npush ebx`n")
[IO.File]::WriteAllText($Path, "extern _HookInputPoll`n`n" + $source, [Text.Encoding]::ASCII)
