# Time compression (key C) with moving soldiers. Host side: host-mods-realtime.c (HookCompress*).
#
# C (loc_13D8B -> loc_11D40) keeps its 100x clock (loc_92F60 = 1000), and:
#  1. it no longer stops the mercs: loc_11D40 called loc_197D8 for each merc, which cancels his
#     walk order; that loop is gone, so a merc sent across the map keeps walking.
#  2. the map is drawn while it runs: the main loop skipped the picture (loc_1CB78) at loc_11222
#     on every pass; now it draws when HookCompressDraw says so (about every 30 ms) and otherwise
#     runs the game logic again at once.
#  3. the steps keep up with the clock: at a step the new frame delay +0xB0 (loc_1C33B, loc_1B781)
#     has the overdue time taken off it (HookCompressStep), so a soldier steps on every logic pass
#     until he has caught up.
# A click still ends compression, enemies arriving still end it (loc_3E508, loc_3F2B5), and it
# is still refused in turns and, with real time until contact, while enemies are in the sector.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookCompressDraw')) { throw 'Compression patch: already applied.' }

function Swap([string]$what, [string]$before, [string]$after) {
    $found = [regex]::Matches($script:source, [regex]::Escape($before)).Count
    if ($found -ne 1) { throw "Compression patch: '$what' expected one match, found $found." }
    $script:source = $script:source.Replace($before, $after)
}

Swap 'mercs keep walking' "mov edx, 0x1`nACTION_CALL`ncall loc_197D8`nloc_11D7E:`n" "loc_11D7E:`n"
Swap 'draw while compressed' "loc_11222:`nmov [loc_284F14], ch`nloc_11228:`n" `
    "loc_11222:`nHOST_HOOK HookCompressDraw`njz compress_draw`nmov [loc_284F14], ch`nloc_11228:`n"
Swap 'step delay 1' "loc_1C33B:`nmov [esi+0xb0], eax`n" "loc_1C33B:`nHOST_HOOK HookGroupPace`nHOST_HOOK HookCompressStep`nmov [esi+0xb0], eax`n"
Swap 'step delay 2' "loc_1B781:`nmov eax, esi`nACTION_CALL`ncall loc_19470`nmov eax, [esi+0xd0]`nsar eax, 0x10`nmov [esi+0xb0], eax`n" `
    "loc_1B781:`nmov eax, esi`nACTION_CALL`ncall loc_19470`nmov eax, [esi+0xd0]`nsar eax, 0x10`nHOST_HOOK HookCompressStep`nmov [esi+0xb0], eax`n"

$code = @'

; ---- time compression with movement (patch-compress.ps1) ----
; the map's picture while compressed, as the main loop draws it at loc_111F7
compress_draw:
xor eax, eax
mov al, [loc_92DD4]
call loc_1CB78
jmp loc_11228
'@
$head = "extern _HookCompressDraw`nextern _HookCompressStep"
$source = $head + "`n`n" + $source.TrimEnd("`n") + "`n" + $code.Replace("`r`n", "`n") + "`n"
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
"Compression patch applied to $Path"
