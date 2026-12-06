# Look at an item on the ground (right-click) with the map zoomed out: no box of unscaled ground
# around the growing picture (applies on top of patch-zoomfar.ps1; host part: HookItemLookTile in
# host-portrait-overlay.c).
#
# loc_26DB0 shows the item's picture growing from the ground icon (loc_26C40 per step, both ways):
# it first puts the tile under the tile cursor back into the frame at the item's place, from
# [loc_93E78] (16 x 14 pixels the redraw saved from the map picture before it drew the cursor,
# loc_15E8C), which takes the cursor off the tile. Then it saves the frame rectangle the picture
# grows in (42 x 16 at -13,-1) and draws every step over that saved background.
#
# At 1x the saved tile is exactly what the frame shows there. Zoomed out (patch-zoomout.ps1,
# patch-zoomfar.ps1) the frame shows the map scaled down and loc_1FB28 / loc_1FB50 give the
# scaled place of the tile, but the tile itself is still the 1x picture: a 16 x 14 block of
# unscaled ground pasted into the scaled map. It became part of the saved background, so every
# step drew it again, and the host (host-zoom.c), which shows frame pixels that differ from the map
# copy unscaled at frame resolution and the rest from the logical view in true colour, showed the
# rectangle around the item as a coarse box of enlarged ground with hard edges. The full-size
# picture covered most of it, which is why only the steps in between showed it.
#
# Zoomed out, the tile now goes back where it belongs (HookItemLookTile): into the map picture and
# the host's logical view (guest_zoom_full) at the tile's place in the view, and the frame
# rectangle over it is drawn again from the map picture, scaled as zoom_copy draws it, into the
# frame and into the host's copy of it (guest_zoom_snap). The cursor is off the tile as at 1x, the
# frame there is again the plain scaled map, so the saved background is too, and the host shows
# only the item's pixels unscaled over its true-colour map. Sizes, timing and positions of the
# animation are unchanged; at 1x and in views that are not zoomed out nothing changes.
#
# loc_27204 (looking at map object 0x94, a 94 x 55 picture) pastes the same tile the same way and
# is left as it is. The zoom patch's routines and variables the hook uses are exported to C below.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$count = 1) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $count) { throw "Item-look patch: '$what' expected $count match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

if ($source.Contains("`nitemlook_tile:`n")) { throw 'Item-look patch: already applied.' }
foreach ($need in "`nzoom_out_test:`n", "`nzoom_geometry:`n", "`nzoom_scale:`n") {
    if (!$source.Contains($need)) { throw "Item-look patch: patch-zoomfar.ps1 is not applied ($($need.Trim()) missing)." }
}

# loc_26DB0: keep the tile number (edx) for the hook, and paste the tile through itemlook_tile.
Swap 'item look: tile number' "mov eax, edx`nmov ecx, 0xe`nACTION_CALL`ncall loc_1FB50`nmov edi, eax`nmov [esp+0x10], eax`n" `
    "mov [_guest_itemlook_tile_no], edx`nmov eax, edx`nmov ecx, 0xe`nACTION_CALL`ncall loc_1FB50`nmov edi, eax`nmov [esp+0x10], eax`n"
Swap 'item look: tile paste' "mov ebx, 0x10`nACTION_CALL`ncall loc_52AE0`nmov edx, [esp+0x8]`nxor eax, eax`nmov al, [edx+loc_100A19]`ncmp eax, 0x75`n" `
    "mov ebx, 0x10`nACTION_CALL`ncall itemlook_tile`nmov edx, [esp+0x8]`nxor eax, eax`nmov al, [edx+loc_100A19]`ncmp eax, 0x75`n"

$exports = foreach ($label in 'zoom_geometry', 'zoom_scale', 'zoom_lw', 'zoom_lh', 'zoom_ow', 'zoom_oh', 'zoom_ox', 'zoom_oy', 'zoom_fw', 'zoom_fh') {
    "global _guest_itemlook_$label`n_guest_itemlook_$label equ $label"
}
$code = "
; ---- item look (patch-itemlook.ps1; HookItemLookTile in host-portrait-overlay.c)
; In place of loc_52AE0 (eax = destination, edx = source, ebx = width, ecx = rows, then the
; destination's and the source's bytes per row on the stack) for loc_26DB0's paste of the tile.
itemlook_tile:
call zoom_out_test
jnz itemlook_tile_out
jmp loc_52AE0
itemlook_tile_out:
HOST_HOOK HookItemLookTile
ret 0x8
" + ($exports -join "`n") + "`n"
$source = "extern _HookItemLookTile`nextern _guest_itemlook_tile_no`n`n" + $source.TrimEnd("`n") + "`n" + $code
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
