# Deployed guard map shortcut and a sector-backed view of the preparation inventory.
# Host side: host-mods-sector-stash.c (the stash's loop, drawing and rules; the hooks at its end).
#
# On the in-mission guard map (loc_427B4) I opens the stash of the sector under the pointer (the
# current sector: the preparation inventory screen with the ground items of the sector instead of
# the base stock; another sector: a read-only remote view of its known items), M closes the map,
# and a GEAR button in the map's footer opens the current sector's stash.
#
#  1. after the guard map's footer (loc_36010)      -> HookStashPaintGear (the GEAR button)
#  2. loc_429EC, every pass of the guard map        -> HookStashMapClick: eax = 1 when GEAR opened
#                                                      the stash (on to loc_42F2F)
#  3. a key of the guard map (stash_map_key marks loc_427B4's own key reading)
#                                                   -> HookStashMapKey: CF = 1 handled
#  4. loc_51648 (the preparation rows) while the stash is open -> stash_draw_rows: HookStashDrawRows
#  5. the preparation background is decoded        -> HookStashCaptureBackground
#  6. the panel animations while the stash is open: the opening footer (stash_opening_footer:
#     HookStashOpeningFooter), its source picture (stash_opening_source), the private transition
#     sounds (stash_transition_sound: HookStashTransitionSound), the flip frames
#     (HookStashFlipFrame), the pointer around the flips and the closing rotation (a copy of the
#     native one at loc_4A325 that C calls, guest_stash_close_rotation)
#
# What stays in the listing: the hook lines, the pointer off / on wrappers around the guard map's
# saved tiles and the flips (pushad, call, popad), stash_map_key (sets a flag around loc_426D0),
# the stash exception to the tactical cursor's top strip, the source redirect and the
# copied closing rotation.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookStashMapKey')) { throw 'Sector stash: already applied.' }
function Swap([string]$before, [string]$after) {
    if ([regex]::Matches($script:source, [regex]::Escape($before)).Count -ne 1) {
        throw "Sector stash: missing or ambiguous anchor: $before"
    }
    $script:source = $script:source.Replace($before, $after)
}
# The morning island map runs outside the tactical display's lifecycle.
Swap "ACTION_CALL`ncall loc_432F4`n" `
     "mov byte [_guest_island_map_visible], 1`nACTION_CALL`ncall loc_432F4`nmov byte [_guest_island_map_visible], 0`n"
# Team mode reaches this point only after both native destination checks pass.
# Clear the previous marker and redraw its cell, then use normal placement.
Swap "cmp eax, 0xff`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_43A2F`nmov eax, [esp+0x4]" @"
cmp eax, 0xff
je stash_place_team
cmp eax, [esp+0x4]
je loc_43A73
call stash_hide_cursor
mov edx, eax
lea eax, [edx+edx*8]
mov byte [eax+loc_22979E], 0
mov eax, loc_22979C
push edx
call loc_41640
pop edx
mov eax, loc_22979C
call loc_419BC
call stash_show_cursor
stash_place_team:
mov eax, [esp+0x4]
"@
# Placement and removal repaint a cell beneath the software pointer. Restore
# its saved pixels first, then let it sample the completed team markers.
Swap "loc_43A73:`nmov edx, [esp+0x4]" "loc_43A73:`ncall stash_hide_cursor`nmov edx, [esp+0x4]"
Swap "call loc_419BC`nACTION_CALL`ncall loc_67C54" "call loc_419BC`ncall stash_show_cursor`nACTION_CALL`ncall loc_67C54"
# Guard and tapper changes use a separate tile-and-footer redraw. Show the
# cursor after both draws, before the game waits for the button release.
Swap "loc_43BE3:`nmov edx, [esp+0x4]" "loc_43BE3:`ncall stash_hide_cursor`nmov edx, [esp+0x4]"
Swap "call loc_36010`nloc_43C15:" "call loc_36010`ncall stash_show_cursor`nloc_43C15:"
# The deployment hover outline also crosses the pointer when moving between
# cells. Keep the existing hidden state during native bulk map draws.
Swap "loc_4147C:`npush ebx" @"
loc_4147C:
cmp byte [_guest_island_map_visible], 0
je stash_draw_sector_outline
cmp byte [loc_284F0B], 0
jne stash_draw_sector_outline
call stash_hide_cursor
call stash_draw_sector_outline
jmp stash_show_cursor
stash_draw_sector_outline:
push ebx
"@
# The tactical cursor can still own a saved rectangle when the native tactical hide is skipped.
# Restore it before replacing the framebuffer so the first map move cannot restore old art.
Swap "loc_427B4:`npush ebx" "loc_427B4:`ncall stash_hide_cursor`nmov byte [_guest_guard_map_open], 1`npush ebx"
Swap "loc_43257:`nadd esp, 0x98" "loc_43257:`nmov byte [_guest_guard_map_open], 0`nadd esp, 0x98"
# Unlike the tactical toolbar, the guard map draws no cursor in the top strip. Its first
# move out of the strip must not restore a saved rectangle from an earlier screen or draw.
Swap "loc_6788F:`ncmp byte [loc_92E4F], 0x0" @"
loc_6788F:
cmp byte [_guest_guard_map_open], 0
je stash_cursor_restore_native
cmp byte [loc_92E70], 0
jne loc_678E3
jmp loc_678A1
stash_cursor_restore_native:
cmp byte [loc_92E4F], 0x0
"@
# The explicit show path can sample a new position while the cursor is off.
# Mark the saved background as valid whenever that path draws a map cursor.
# The hidden top-strip branch still sets the flag to 1 without drawing.
Swap "loc_673FA:`nmov edx, [loc_229D04]" @"
loc_673FA:
cmp byte [_guest_guard_map_open], 0
je stash_cursor_show_native
mov byte [loc_92E70], 0
stash_cursor_show_native:
mov edx, [loc_229D04]
"@
Swap "call loc_36010`nxor ebx, ebx`nmov bl, [loc_22A039]" `
     "call loc_36010`nHOST_HOOK HookStashPaintGear`nxor ebx, ebx`nmov bl, [loc_22A039]"
Swap "loc_429EC:`nACTION_CALL`ncall loc_673AC`n" `
     "loc_429EC:`nACTION_CALL`ncall loc_673AC`nHOST_HOOK HookStashMapClick`ntest al, al`njnz near loc_42F2F`n"
# Save and restore highlighted tiles with a clean framebuffer. A steady
# pointer stays drawn on passes that do not change the selected sector.
Swap "jge near loc_429EC`nimul eax, edi, 0x140" "jge near loc_429EC`ncall stash_hide_cursor`nimul eax, edi, 0x140"
Swap "jz near loc_42BEE`npush 0xd" "jz near loc_42BEE`ncall stash_hide_cursor`npush 0xd"
Swap "loc_42CEB:`nxor ebx, ebx" "loc_42CEB:`ncall stash_hide_cursor`nxor ebx, ebx"
Swap "loc_42F25:`nACTION_CALL`ncall loc_67C54" "loc_42F25:`ncall stash_show_cursor`nACTION_CALL`ncall loc_67C54"
Swap "loc_42F2F:`nmov eax, loc_22A3FC" "loc_42F2F:`ncall stash_show_cursor`nmov eax, loc_22A3FC"
Swap "sar eax, 0x18`nACTION_CALL`ncall loc_426D0`ntest eax, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_4294A" `
     "sar eax, 0x18`nACTION_CALL`ncall stash_map_key`ntest eax, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_4294A"
$guardKey = "movsx eax, al`nACTION_CALL`ncall loc_754D7`ncmp eax, 0xd`nACTION_CONDITIONAL_JUMP_FORWARD`njb loc_426FF"
Swap "call loc_560F4`n$guardKey" "call loc_560F4`nHOST_HOOK HookStashMapKey`njc near loc_42735`n$guardKey"
Swap "loc_51648:`npush edx" "loc_51648:`ncmp byte [_guest_stash_active], 0`njne near stash_draw_rows`npush edx"
Swap "call loc_532BC`nHOST_HOOK HookMickyPrepBackground" `
     "call loc_532BC`nHOST_HOOK HookStashCaptureBackground`nHOST_HOOK HookMickyPrepBackground"
Swap "call loc_51648`nACTION_CALL`ncall loc_67BF0`nACTION_CALL`ncall loc_46BF4" `
     "call loc_51648`nACTION_CALL`ncall loc_67BF0`ncall stash_present_inventory"
Swap "call loc_36010`nmov edx, loc_22A3FC`nloc_47BAD:" `
     "call stash_opening_footer`nmov edx, loc_22A3FC`nloc_47BAD:"
Swap "add edx, loc_22A4EF`nACTION_CALL`ncall loc_52AE0`nloc_47C8B:" `
     "call stash_opening_source`nACTION_CALL`ncall loc_52AE0`nloc_47C8B:"
Swap "call loc_5CB34`nmov edx, 0x7`nmov edi, 0xadc0" `
     "call stash_transition_sound`nmov edx, 0x7`nmov edi, 0xadc0"
Swap "call loc_5CB34`nloc_512BD:" "call stash_transition_sound`nloc_512BD:"
Swap "call loc_532BC`nmov ebx, loc_22A3FC`nmov [loc_229D18], eax`nmov edx, 0x1`nloc_5136F:" `
     "call loc_532BC`nHOST_HOOK HookStashFlipFrame`nmov ebx, loc_22A3FC`nmov [loc_229D18], eax`nmov edx, 0x1`nloc_5136F:"
Swap "loc_51384:`nACTION_CALL`ncall loc_41608" "loc_51384:`nACTION_CALL`ncall stash_flip_present"
Swap "call loc_41608`nmov eax, 0xc9`nmov ecx, 0x2" "call stash_flip_present`nmov eax, 0xc9`nmov ecx, 0x2"
Swap "loc_47C5A:`ncmp esi, 0x1" "loc_47C5A:`ncall stash_hide_active_cursor`ncmp esi, 0x1"
Swap "loc_47CC3:`nmov ebx, [esp+0x4]" "loc_47CC3:`ncall stash_show_active_cursor`nmov ebx, [esp+0x4]"

# The tactical interface reserves the top 16 rows. The stash has an equipment slot there,
# and a held item's cursor can extend into that strip before the pointer itself reaches it.
Swap "jge loc_673FA`ncmp byte [loc_92E4F], 0x0" `
     "jge loc_673FA`ncmp byte [_guest_stash_active], 0`njne loc_673FA`ncmp byte [loc_92E4F], 0x0"
Swap "jge loc_679D0`ncmp byte [loc_92E4F], 0x0" `
     "jge loc_679D0`ncmp byte [_guest_stash_active], 0`njne loc_679D0`ncmp byte [loc_92E4F], 0x0"
# Held art starts eight pixels above the hotspot. Keep its saved background in the frame.
Swap "loc_67A28:`npush esi" `
     "loc_67A28:`ncmp byte [_guest_stash_active], 0`nje stash_cursor_y_ready`ntest edx, edx`njns stash_cursor_y_ready`nxor edx, edx`nstash_cursor_y_ready:`npush esi"

# Preparation stock and equipment clicks already have their row or slot resolved here.
Swap "loc_49E91:`nACTION_CALL`ncall loc_51A24" `
     "loc_49E91:`nHOST_HOOK HookPrepQuickTake`njc near loc_49E96`nACTION_CALL`ncall loc_51A24"
Swap "mov eax, [esp+0x88]`nmov bh, [loc_284F1F]`nmov [esp+0x84], eax`ntest bh, bh" `
     "mov eax, [esp+0x88]`nmov bh, [loc_284F1F]`nmov [esp+0x84], eax`nHOST_HOOK HookPrepQuickReturn`njc near loc_489AC`ntest bh, bh"

# The mouse wheel over the item list: one row per notch (HookPrepWheel, HookPrepWheelRows). Every
# pass of the preparation loop asks for a notch; one sends the pass down the arrow button's click
# path (prep_wheel_go), and in the four arrow blocks edx starts at 3 instead of 0 for it (one row).
Swap "loc_489FA:`nmov ax, [loc_22A46C]`nand eax, 0x104`nand eax, 0xffff`nsetnz al`nmov [loc_284F1F], al`nACTION_CALL`ncall loc_5616C" `
     "loc_489FA:`nmov ax, [loc_22A46C]`nand eax, 0x104`nand eax, 0xffff`nsetnz al`nmov [loc_284F1F], al`nHOST_HOOK HookPrepWheel`njnz near prep_wheel_go`nACTION_CALL`ncall loc_5616C"
Swap "jz near loc_49463`nmov esi, [loc_229C88]`nxor edx, edx`n" "jz near loc_49463`nmov esi, [loc_229C88]`nxor edx, edx`nHOST_HOOK HookPrepWheelRows`n"
Swap "loc_49463:`nmov esi, [loc_229C7C]`nxor edx, edx`n" "loc_49463:`nmov esi, [loc_229C7C]`nxor edx, edx`nHOST_HOOK HookPrepWheelRows`n"
Swap "jz near loc_4952A`nmov esi, [loc_229C88]`nxor edx, edx`n" "jz near loc_4952A`nmov esi, [loc_229C88]`nxor edx, edx`nHOST_HOOK HookPrepWheelRows`n"
Swap "loc_4952A:`nmov esi, [loc_229C7C]`nxor edx, edx`n" "loc_4952A:`nmov esi, [loc_229C7C]`nxor edx, edx`nHOST_HOOK HookPrepWheelRows`n"

# REPAIR duty: spend points remaining after the mechanic's own items on eligible teammates, then optionally the base pool.
Swap "cmp ecx, 0x18`nACTION_CONDITIONAL_JUMP_BACKWARD`njnz near loc_486C0`nmov edi, [esp+0x1c]`n" "cmp ecx, 0x18`nACTION_CONDITIONAL_JUMP_BACKWARD`njnz near loc_486C0`nHOST_HOOK HookRepairStock`nmov edi, [esp+0x1c]`n"

# Drinking: with a canteen or six-pack on the pointer a click on the merc's portrait counts like one on the silhouette's head (HookDrinkArea).
Swap "mov ecx, 0x56`nmov ebx, 0x9c`nmov edx, 0x3e`nmov eax, 0x6c`nACTION_CALL`ncall loc_67C0C`n" "HOST_HOOK HookDrinkArea`n"

# Reuse the native top-panel closing loop with the stash's saved map.
$rotation = [regex]::Match($source, '(?ms)^loc_4A325:\n(.*?)^ACTION_CALL\ncall loc_67BF0\nmov ecx, 0xffffffff')
if (!$rotation.Success) { throw 'Sector stash: missing preparation closing rotation.' }
$closingRotation = [regex]::Replace($rotation.Groups[1].Value, 'loc_4A(34D|365|37F|3AA|3BB)\b', 'stash_close_$1')
$closingRotation = $closingRotation.Replace('call loc_5CB34', 'call stash_transition_sound')
$closingRotation = $closingRotation.Replace("stash_close_37F:`n", "stash_close_37F:`ncall stash_hide_cursor`n")
$closingRotation = $closingRotation.Replace("stash_close_3BB:`n", "stash_close_3BB:`ncall stash_show_cursor`n")

$hooks = 'HookStashPaintGear', 'HookStashMapClick', 'HookStashMapKey', 'HookStashDrawRows', 'HookStashCaptureBackground',
    'HookStashOpeningFooter', 'HookStashPresentDivider', 'HookStashTransitionSound', 'HookStashFlipFrame', 'HookPrepQuickTake', 'HookPrepQuickReturn', 'HookPrepWheel', 'HookPrepWheelRows', 'HookRepairStock', 'HookDrinkArea'
$header = (@('extern _guest_stash_active', 'extern _guest_stash_saved', 'extern _guest_stash_composing',
    'extern _guest_stash_map_keyboard', 'extern _guest_guard_map_open', 'extern _guest_island_map_visible') + ($hooks | ForEach-Object { "extern _$_" })) -join "`n"

$code = @'

; Slots 4 and 5 belong to the current bank. The stash uses private copies
; of the corresponding preparation samples while the tactical bank is live.
stash_transition_sound:
cmp byte [_guest_stash_active], 0
je loc_5CB34
HOST_HOOK HookStashTransitionSound
ret

stash_flip_present:
cmp byte [_guest_stash_active], 0
je loc_41608
call stash_hide_cursor
HOST_HOOK HookStashPresentDivider
call loc_41608
jmp stash_show_cursor

stash_hide_active_cursor:
cmp byte [_guest_stash_active], 0
je stash_cursor_done
stash_hide_cursor:
pushad
call loc_67BF0
popad
ret

stash_show_active_cursor:
cmp byte [_guest_stash_active], 0
je stash_cursor_done
stash_show_cursor:
pushad
call loc_673AC
popad
stash_cursor_done:
ret

; Only loc_427B4 (the in-mission guard map) calls this code.
stash_map_key:
mov byte [_guest_stash_map_keyboard], 1
call loc_426D0
mov byte [_guest_stash_map_keyboard], 0
ret

stash_present_inventory:
cmp byte [_guest_stash_composing], 0
je loc_46BF4
ret

stash_opening_footer:
cmp byte [_guest_stash_active], 0
je loc_36010
HOST_HOOK HookStashOpeningFooter
ret 4

stash_opening_source:
cmp byte [_guest_stash_active], 0
je .preparation
add edx, _guest_stash_saved
ret
.preparation:
add edx, loc_22A4EF
ret

; a wheel notch over the list: as a click on arrow button eax (12 up, 13 down) in the loop at
; loc_492EB, whose button id is the byte [esp+0x88] and whose jump table index is ecx. edi = 1 marks
; the pass as handled (loc_495BD -> loc_49D33 skips the list click), else the item under the
; pointer would be picked up as if it had been clicked.
prep_wheel_go:
mov edi, 0x1
mov [esp+0x88], eax
sub eax, 0xa
mov ecx, eax
jmp dword near [ecx*4+loc_48908]

; loc_51648 while the stash is open
stash_draw_rows:
HOST_HOOK HookStashDrawRows
ret
'@

[IO.File]::WriteAllText($Path, $header + "`n`n" +
    $source.TrimEnd("`n") + "`n" + $code.Replace("`r`n", "`n") +
    "`nglobal _guest_stash_close_rotation`n_guest_stash_close_rotation:`n$closingRotation" + "ret`n", [Text.Encoding]::ASCII)
