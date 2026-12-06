# Show Through (docs\show-through.md): with "showThrough" on in settings.json, mercs and seen enemies
# that scenery covers (tree tops, roofs, walls, tall objects) show through it as a checkerboard.
# The logic is in source\host\host-show-through.c:
#   HookShowThroughSoldier  before the soldier's blit in loc_165E8 (call loc_52425; its arguments are
#                           on the stack): the soldier's pixels into the soldier layer;
#   HookShowThroughTexts    at the end of loc_165E8 (loc_1697F): texts drawn after the sprite are not
#                           scenery;
#   HookShowThroughApply    in the tactical redraw loc_176C8 after loc_17098 (the overhead layer),
#                           before bullets, effects, cursor and texts: covered soldier pixels back
#                           on every other pixel. Runs on every redraw (it also reads the setting).
# The soldier layer also carries tactical camo into the window with Show Through disabled.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookShowThrough')) { throw 'Show-through patch: already applied.' }

function Swap([string]$what, [string]$needle, [string]$replacement) {
    $first = $script:source.IndexOf($needle, [StringComparison]::Ordinal)
    if ($first -lt 0 -or $script:source.IndexOf($needle, $first + 1, [StringComparison]::Ordinal) -ge 0) {
        throw "Show-through patch: '$what' must match exactly once."
    }
    $script:source = $script:source.Remove($first, $needle.Length).Insert($first, $replacement)
}

Swap 'soldier blit' "push ebx`ncall loc_52425`nmov cl, [esi+0x1d2]`n" `
    "push ebx`ncmp byte [esi+0x1b1], 0`nje tactical_camo_done`nHOST_HOOK HookTacticalCamo`ntactical_camo_done:`nHOST_HOOK HookShowThroughSoldier`ncall loc_52425`nmov cl, [esi+0x1d2]`n"
Swap 'soldier end' "loc_1697F:`nadd esp, 0xc`npop ebp`n" `
    "loc_1697F:`nHOST_HOOK HookShowThroughTexts`nadd esp, 0xc`npop ebp`n"
Swap 'pass end' "mov dword [_guest_zoom_busy], 0x0`nloc_17B22:`n" "mov dword [_guest_zoom_busy], 0x0`nloc_17B22:`nHOST_HOOK HookShowThroughPublish`n"
Swap 'after the overhead layer' "call loc_17098`nACTION_CALL`ncall loc_17548`n" `
    "call loc_17098`nHOST_HOOK HookShowThroughApply`nACTION_CALL`ncall loc_17548`n"
$source = "extern _HookShowThroughSoldier`nextern _HookShowThroughTexts`nextern _HookShowThroughApply`nextern _HookShowThroughPublish`nextern _HookTacticalCamo`n" + $source
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
'Show-through patch applied.'
