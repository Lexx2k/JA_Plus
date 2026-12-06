# Floating portraits on the tactical screen (settings.json "portraitOverlay": 1; host part:
# host-portrait-overlay.c, which holds all the logic; applies on top of all other patches, after
# patch-zoomfar.ps1 and patch-group.ps1).
#
# With the setting on, the plain tactical view shows the map from edge to edge between the top
# bar and the bottom bar, and the eight portrait boxes at half size in one column at the left (or
# right) edge, floating over the map. The host draws that picture; the game is changed as little
# as possible:
#
#  - The game stays in its normal view (loc_92DDF = 1), so everything it does with portraits
#    keeps working: drawing (loc_32EB8 / loc_330C0 / loc_331A4), frames, action points, the face
#    animation, the hover highlight, the click path loc_11714 (two-step selection, Ctrl + click,
#    give an item, right click = turn the box over and use its three switches with the pointer
#    kept inside the box).
#  - The map area of that view becomes the one of the wide view (0,14 320x168, 20 x 12 tiles): the
#    host writes the zoom patch's table of each mode's own view (zoom_n_*) and the view is resized
#    with zoom_resize, exactly as a change of the zoom level does. All zoom levels work from
#    that table.
#  - The portrait boxes move out of the frame. Their places (loc_93686: x, y per slot) point at a
#    "portrait page" below the visible frame: lines 200.. of the frame memory (the host's frame has
#    409 lines) and of the back buffer [loc_93E60] (moved by the host to a larger array). The game
#    draws and blits its boxes there with its own routines, unscaled; the host reads them from
#    there and draws them at half size into the window picture. A pointer position over a
#    floating box is given to the game as the matching position on the page, so the game's own
#    hit tests and the pointer limits it sets for a turned-over box apply as they are.
#
# What had to change in the game for a pointer below line 200:
#  1. loc_67A28 (draws the pointer) cuts the pointer picture off at line 200; a pointer on the
#     page would get a negative height. The limit is the variable guest_pov_limit (200, or 400
#     while the page is in use).
#  2. The mouse dispatcher (loc_14201 ..): below the map area it takes line 199 and more as "scroll
#     the map down"; lines from 200 go on to the portraits instead. At loc_1463A it tries the
#     left column's slots when the pointer is left of the map and the right column's otherwise,
#     and loc_11714 itself only tests the lines of a box; with the page in use the host names the
#     slot under the pointer (HostPortraitSlot) and only that slot's loc_11714 runs.
#  3. loc_682AC (limits the pointer) keeps the lower limit for the game's own mouse handler in
#     loc_337CD0; a limit of 199 (the whole frame) becomes guest_pov_limit - 1.
#
# When the layout changes. HostPortraitSync decides (reason in the first argument) and, when it
# has rewritten the tables, the view is resized and the game draws all eight boxes at their new
# places (the loop at the end of loc_2F928):
#     0  every pass of the tactical main loop (before zoom_tick, start of loc_13490)
#     1  the start of every tactical redraw (loc_176C8): a menu over the darkened map
#        (loc_93DBE) gets the normal layout, and the floating layout comes back with the first
#        redraw after it
#     2 / 4  entering / leaving what is laid out beside the side portraits or between them: the
#        inventory (loc_54D50), the island map (loc_1328C), a merc's speech (loc_299B8, loc_297D4,
#        loc_288DC: large face over his box, text beside it), a merc's figures (loc_3FF3C, button
#        held on his bars): normal layout while they are open
#     5  the tactical screen ends (loc_107BC returns): the tables are the game's own again
#     3  a change of view (loc_248E4, al = new view): normal layout first, so that the overview
#        and the wide and full views are exactly the game's own
# With the setting off HostPortraitSync returns at once, guest_pov_limit stays 200 and every
# changed place runs the original instructions with the original values.
#
# The watch of a paused game (loc_1632C, the view's top left corner) is moved right by
# guest_pov_watch map pixels, so that it stands beside a left column and not under it.
#
# The interface picture: loc_2F928 loads it into the back buffer; HostPortraitArt lets the host
# keep a copy (the empty portrait boxes of slots without a merc, put back when the normal layout
# returns).
#
# Every place is a HOST_HOOK line (source\host\host-hook.h; the hooks are at the end of
# host-portrait-overlay.c), or a changed operand (guest_pov_limit, guest_pov_watch: C variables).
# The wrappers that put a hook before and after a routine (the routine's own code goes on under a
# new label) stay here. The zoom patch's labels the host needs are exported to C below.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$what, [string]$needle, [string]$replacement) {
    $needle = $needle.Replace("`r`n", "`n"); $replacement = $replacement.Replace("`r`n", "`n")
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne 1) { throw "Portrait overlay patch: '$what' expected 1 match, found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

if ($source.Contains("HOST_HOOK HookPovTick")) { throw 'Portrait overlay patch: already applied.' }
foreach ($need in "`nzoom_n_left:`n", "`nzoom_eff:`n", "`nzoom_resize:`n", "`nzoom_tick:`n") {
    if (!$source.Contains($need)) { throw "Portrait overlay patch: patch-zoomfar.ps1 is not applied ($($need.Trim()) missing)." }
}

# The native stab/drown inset grows inside a saved 120x60 rectangle.
# LEA left ZF from "cmp eax, 4" intact, so the first right portrait skipped
# horizontal alignment on every frame. Anchor to the saved right edge.
Swap 'right portrait action clip' "loc_28BB9:`nlea eax, [ebx+esi+0xfffffeca]`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_28BC4`nsub ebx, eax`n" @"
loc_28BB9:
mov ebx, [esp+0x64]
add ebx, 0x78
sub ebx, esi

"@
# When the layout changes.
Swap 'main loop pass' "call zoom_tick`n" "HOST_HOOK HookPovTick`ncall zoom_tick`n"
Swap 'tactical redraw' "loc_176C8:`ncall zoom_menu`n" "loc_176C8:`nHOST_HOOK HookPovRedraw`ncall zoom_menu`n"
Swap 'change of view' "loc_248E4:`ncall zoom_unzoom`n" "loc_248E4:`nHOST_HOOK HookPovMode`ncall zoom_unzoom`n"
Swap 'inventory' "loc_54D50:`npush ebx`npush ecx`npush esi`nsub esp, 0x8`nmov esi, eax`n" `
    "loc_54D50:`nHOST_HOOK HookPovInventory`ncall pov_inventory`nHOST_HOOK HookPovInventoryEnd`nret`npov_inventory:`npush ebx`npush ecx`npush esi`nsub esp, 0x8`nmov esi, eax`n"
# EAX starts at one soldier stride. Tie both biased field addresses to the
# soldier table so the inventory clears the active records after relocation.
Swap 'inventory actor fields' "loc_54DA8:`nadd eax, 0x200`nmov [eax+loc_FA913], dl`nmov [eax+loc_FA888], dl" `
    "loc_54DA8:`nadd eax, 0x200`nmov [eax+loc_FA958+0x1bb-0x200], dl`nmov [eax+loc_FA958+0x130-0x200], dl"
# Discard inventory range marks before rebuilding the field portraits.
Swap 'inventory range on exit' "loc_54E2F:`nmov al, [esp]" "loc_54E2F:`nHOST_HOOK HookPovClearInventoryReach`nmov al, [esp]"
Swap 'inventory range on load' "loc_2D7F4:`nHOST_HOOK HookRtLoaded" `
    "loc_2D7F4:`nHOST_HOOK HookPovClearInventoryReach`nHOST_HOOK HookRtLoaded"
# loc_1328C fades the field out before this call and back in after rebuilding it.
# The two screens exchange ownership while the palette is black.
Swap 'sector map' "ACTION_CALL`ncall loc_427B4`nACTION_CALL`ncall loc_2A990`n" `
    "HOST_HOOK HookPovIslandMap`nACTION_CALL`ncall loc_427B4`nHOST_HOOK HookPovModalEnd`nACTION_CALL`ncall loc_2A990`n"
Swap 'tactical screen' "loc_107BC:`npush ebx`npush ecx`npush edx`npush esi`npush edi`npush ebp`nmov ebp, esp`nsub esp, 0x8`nxor dl, dl`n" `
    "loc_107BC:`ncall pov_tactical`nHOST_HOOK HookPovLeft`nret`npov_tactical:`npush ebx`npush ecx`npush edx`npush esi`npush edi`npush ebp`nmov ebp, esp`nsub esp, 0x8`nxor dl, dl`n"
# What is laid out beside a side portrait: a merc's speech (large face and text), his figures.
Swap 'speech' "loc_299B8:`npush esi`npush edi`npush ebp`nsub esp, 0x2c`n" "loc_299B8:`nHOST_HOOK HookPovModal`npush esi`npush edi`npush ebp`nsub esp, 0x2c`n"
Swap 'speech end' "loc_29D49:`nadd esp, 0x2c`n" "loc_29D49:`nHOST_HOOK HookPovModalEnd`nadd esp, 0x2c`n"
Swap 'speech, second routine' "loc_297D4:`npush ebx`npush ecx`npush esi`npush edi`npush ebp`nsub esp, 0x24`n" `
    "loc_297D4:`nHOST_HOOK HookPovModal`ncall pov_speech2`nHOST_HOOK HookPovModalEnd`nret`npov_speech2:`npush ebx`npush ecx`npush esi`npush edi`npush ebp`nsub esp, 0x24`n"
Swap 'speech, third routine' "loc_288DC:`npush ebx`npush ecx`npush esi`npush edi`npush ebp`nsub esp, 0x7c`n" `
    "loc_288DC:`nHOST_HOOK HookPovModal`ncall pov_speech3`nHOST_HOOK HookPovModalEnd`nret`npov_speech3:`npush ebx`npush ecx`npush esi`npush edi`npush ebp`nsub esp, 0x7c`n"

# Campaign portrait text in loc_28C84. German uses a wider column, moved up
# and left, and one scanline less between lines (German JA.EXE file offset 0x47b92).
Swap 'campaign portrait dialogue layout' `
    "mov al, [loc_949EC]`nsub al, 0x2`npush 0x1`nmovsx eax, al`npush eax`npush 0x2`npush 0x0`npush dword 0x82`npush 0x7`npush 0x4b`nmov ebx, 0x8`nmov edx, 0xed`n" `
    "mov al, [loc_949EC]`nsub al, [_guest_campaign_dialogue_line_trim]`npush 0x1`nmovsx eax, al`npush eax`npush 0x2`npush 0x0`npush dword [_guest_campaign_dialogue_width]`npush dword [_guest_campaign_dialogue_top]`npush dword [_guest_campaign_dialogue_left]`nmov ebx, 0x8`nmov edx, 0xed`n"

# Buttons 19 through 24 are the tactical toolbar. Use whole stringtable labels
# instead of copying them to the English executable's six-byte slots.
Swap 'tactical toolbar labels' `
    "add eax, loc_966C9`nACTION_CALL`ncall loc_358D0`n" `
    "add eax, loc_966C9`ncmp eax, loc_966C9+19*6`njb pov_toolbar_draw`ncmp eax, loc_966C9+24*6`nja pov_toolbar_draw`nHOST_HOOK HookTacticalToolbarLabel`npov_toolbar_draw:`nACTION_CALL`ncall loc_358D0`n"
Swap 'figures' "loc_3FF3C:`npush ebx`npush ecx`npush edx`npush esi`npush edi`npush ebp`nsub esp, 0x4`n" `
    "loc_3FF3C:`nHOST_HOOK HookPovModal`ncall pov_figures`nHOST_HOOK HookPovModalEnd`nret`npov_figures:`npush ebx`npush ecx`npush edx`npush esi`npush edi`npush ebp`nsub esp, 0x4`n"
Swap 'interface picture' "call loc_532BC`nmov [loc_229D18], eax`nloc_2F983:`n" "call loc_532BC`nmov [loc_229D18], eax`nHOST_HOOK HookPovArt`nloc_2F983:`n"
# A pointer below line 200.
Swap 'pointer height' "loc_67A83:`nmov eax, 0xc8`n" "loc_67A83:`nmov eax, [_guest_pov_limit]`n"
Swap 'scroll down' "jle loc_1463A`ncmp eax, 0xc6`n" "jle loc_1463A`ncmp eax, 0xc8`njge near loc_1463A`ncmp eax, 0xc6`n"
Swap 'portrait dispatch' "loc_1463A:`nmov eax, [loc_229D00]`ncmp eax, [loc_229CB8]`n" `
    "loc_1463A:`nHOST_HOOK HookPovDispatch`njnz near loc_146DD`nmov eax, [loc_229D00]`ncmp eax, [loc_229CB8]`n"
Swap 'pointer limit' "mov [loc_337CD0], ecx`n" "HOST_HOOK HookPovYmax`n"
# The watch of a paused game (loc_1632C at the view's top left corner) stands beside a left column.
Swap 'watch, whole redraw' "mov edx, 0x1c`nmov eax, 0x20`nACTION_CALL`ncall loc_1632C`n" "mov edx, 0x1c`nmov eax, 0x20`nadd eax, [_guest_pov_watch]`nACTION_CALL`ncall loc_1632C`n"
Swap 'watch, its tiles redrawn' "sub edx, edi`nlea ecx, [edx+0x20]`nmov esi, 0x38`n" "sub edx, edi`nlea ecx, [edx+0x20]`nadd ecx, [_guest_pov_watch]`nmov esi, 0x38`n"

# Follow the actual battle sound and draw the mouth between the native blink and status icons.
# The large dialogue portrait was just copied from its resting frame. Omit the
# timed blink overlay while the dialogue loop's speaking flag is set. All of it only with
# settings.json "tacticalMouth" on (guest_tactical_mouth, host-tactical-mouth.c).
Swap 'dialogue portrait eyes' "mov eax, [esp+0x1c]`nxor edx, edx`nACTION_CALL`ncall loc_27D64`nmov eax, [esp+0x18]" `
    "cmp byte [_guest_tactical_mouth], 0`njz portrait_dialogue_eyes`ncmp byte [esp+0x50], 0`njnz portrait_dialogue_mouth`nportrait_dialogue_eyes:`nmov eax, [esp+0x1c]`nxor edx, edx`nACTION_CALL`ncall loc_27D64`nportrait_dialogue_mouth:`nmov eax, [esp+0x18]"
# The two field-speech callers have the soldier in esi and have just loaded the large sheet.
Swap 'camo on field speech, first caller' "call loc_29544`nxor eax, eax`nmov ecx, 0x1388`n" `
    "HOST_HOOK HookDetailedPortraitSpeechStart`ncall loc_29544`nHOST_HOOK HookDetailedPortraitSpeechEnd`nxor eax, eax`nmov ecx, 0x1388`n"
Swap 'camo on field speech, second caller' "call loc_29544`nloc_29C23:`n" `
    "HOST_HOOK HookDetailedPortraitSpeechStart`ncall loc_29544`nHOST_HOOK HookDetailedPortraitSpeechEnd`nloc_29C23:`n"
Swap 'battle voice started' "mov eax, esi`nloc_5CC3E:`n" "mov eax, esi`nHOST_HOOK HookTacticalVoiceStarted`nloc_5CC3E:`n"
Swap 'tactical mouth cadence' "HOST_HOOK HookPovTick`ncall zoom_tick`n" "HOST_HOOK HookPovTick`nHOST_HOOK HookTacticalMouthTick`ncall zoom_tick`n"
Swap 'normal portrait mouth' "loc_31DE8:`ncmp byte [esi+0x189]" "loc_31DE8:`nHOST_HOOK HookTacticalMouthPanel`nHOST_HOOK HookDetailedPortraitPanel`ncmp byte [esi+0x189]"
# Detailed portraits elsewhere (host-detailed-portraits.c): what fills each face cache, and every
# copy out of one. The fill hook follows the roster patch's own hook in loc_28721.
Swap 'detailed portraits, cache fill' "HOST_HOOK HookCustomMercSmallPortrait`nmov eax, [loc_93E60]`n" "HOST_HOOK HookCustomMercSmallPortrait`nHOST_HOOK HookDetailedPortraitFill`nmov eax, [loc_93E60]`n"
Swap 'detailed portraits, copy' "loc_52AE0:`npush esi`npush edi`npush ebp`nsub esp, 0x4`n" "loc_52AE0:`nHOST_HOOK HookDetailedPortraitBlit`npush esi`npush edi`npush ebp`nsub esp, 0x4`n"
Swap 'detailed portraits, masked copy' "loc_52C98:`npush esi`npush edi`npush ebp`nsub esp, 0x10`n" "loc_52C98:`nHOST_HOOK HookDetailedPortraitBlit`npush esi`npush edi`npush ebp`nsub esp, 0x10`n"
Swap 'wide portrait mouth' "loc_32200:`ncmp byte [esi+0x189]" "loc_32200:`nHOST_HOOK HookTacticalMouthWide`ncmp byte [esi+0x189]"
Swap 'enter tactical' "pov_tactical:`npush ebx`n" "pov_tactical:`nHOST_HOOK HookTacticalMouthReset`npush ebx`n"
Swap 'confirmed save load' "loc_2C8CF:`nmov byte [loc_92DE1], 0x1`n" "loc_2C8CF:`nmov byte [loc_92DE1], 0x1`nHOST_HOOK HookTacticalMouthReset`n"
$hooks = 'HookTacticalVoiceStarted', 'HookTacticalMouthTick', 'HookTacticalMouthPanel', 'HookTacticalMouthWide', 'HookTacticalMouthReset',
    'HookDetailedPortraitPanel', 'HookDetailedPortraitFill', 'HookDetailedPortraitBlit', 'HookDetailedPortraitSpeechStart', 'HookDetailedPortraitSpeechEnd',
    'HookPovTick', 'HookPovRedraw', 'HookPovModal', 'HookPovIslandMap', 'HookPovInventory', 'HookPovMode', 'HookPovModalEnd', 'HookPovLeft', 'HookPovArt',
    'HookPovDispatch', 'HookPovYmax', 'HookTacticalToolbarLabel', 'HookPovClearInventoryReach', 'HookPovInventoryEnd'
$head = (@($hooks | ForEach-Object { "extern _$_" }) + 'extern _guest_pov_limit' + 'extern _guest_pov_watch' + 'extern _guest_tactical_mouth' +
    'extern _guest_campaign_dialogue_line_trim' + 'extern _guest_campaign_dialogue_width' +
    'extern _guest_campaign_dialogue_top' + 'extern _guest_campaign_dialogue_left') -join "`n"
# the zoom patch's labels host-portrait-overlay.c needs
$exports = foreach ($label in 'zoom_n_left', 'zoom_n_top', 'zoom_n_w', 'zoom_n_h', 'zoom_n_cols', 'zoom_n_rows', 'zoom_eff', 'zoom_resize') {
    "global _guest_pov_$label`n_guest_pov_$label equ $label"
}
$code = "`n; ---- patch-portraitoverlay.ps1: floating portraits (host-portrait-overlay.c) ----`n" + ($exports -join "`n") + "`n"
$source = $head + "`n`n" + $source.TrimEnd("`n") + "`n" + $code
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
