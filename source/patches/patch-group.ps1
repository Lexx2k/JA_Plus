# Several mercs selected at once on the tactical screen, outside turn-based combat
# (host part: host-mods-group.c; applies after patch-zoomfar.ps1, before patch-zoomflicker.ps1).
# Once four scripts (patch-group.ps1 .. patch-group4.ps1); this one has their final behaviour.
#
# The game's state. loc_92DCB is the turn-based combat flag: the main loop sets it to 1 when an
# enemy is seen in the sector and back to 0 when none is left (loc_1095A .. loc_10A01). While it is
# 1 every action costs action points and the numbers are drawn (portraits: loc_32266, tile
# cursor: loc_24123); while it is 0 actions are free, no numbers are shown, the DONE button is
# greyed and several mercs walk at the same time (each order runs on its own; the game even has
# ALL-MOVE: hold the left button, click the right one, every merc goes to that tile). This patch acts only
# while loc_92DCB is 0; in combat everything is as before and the multi-selection is dropped.
#
# The game's single selection: loc_284F11 is the merc who gets the orders (loc_17D80 sets it,
# reached through loc_1148C "select merc": map click on a merc, portrait click, keys 1-8);
# loc_284F0E is the merc whose portrait carries the yellow frame (loc_3349C; loc_333B8 draws it
# with loc_3341C colour 0xff, the other portraits get their plain frame from loc_335F8). Both stay
# as they are: the merc in loc_284F11 is the leader of the multi-selection.
#
# Orders. A press on the map goes to loc_1D9B8; on an own merc it selects him (loc_1148C), on
# another tile with a merc selected it calls loc_1CFEC, which follows the pointer while the button
# is held (a drag of more than 16 pixels becomes the leave-the-sector arrow when the merc stands at
# that edge, loc_30FA0 / loc_31344, taken out by patch-edge-travel.ps1; both buttons = ALL-MOVE) and on release gives the order with
# loc_1C608 (merc, tile, ...): the path (loc_1D32C, path finder loc_40810), "Can't move there!"
# (loc_9A0EB) when there is none, the walk. With the "confirm moves" option (loc_1163C6) loc_1C608
# first shows the path and waits for a second click (loc_1C514). A tile a merc can stand on:
# loc_72578 (walkable, no deep water, no gas without mask, nobody standing there, reachable).
#
# What this patch adds (data in host-mods-group.c: group_mask = selected slots 0-7, group_leader =
# loc_284F11 when it was made; the selection is valid only while loc_284F11 is still that merc and
# loc_92DCB is 0):
#  1. Rubber band (HookGroupDrag, HookGroupRelease, HookGroupOverlay): in loc_1CFEC, once the
#     pointer has moved 4 pixels from the press, a rectangle follows it (drawn into the frame after
#     the map, every redraw: group_overlay, after zoom_snapshot so the zoomed-out true-colour
#     picture keeps it). (The game's leave-the-sector drag once had priority; patch-edge-travel.ps1
#     replaced it with the travel arrow at the map edge.) On release every own merc whose figure
#     centre is inside is selected (pointer converted with zoom_unscale, so at every zoom level);
#     no order is given. A press without a drag is unchanged. The terrain rejected before the
#     move-order loop uses HookGroupBlockedDrag; a press under the "no" pointer (0xb5: a wall, a
#     tile nobody can reach), which never reaches loc_1CFEC, HookGroupNoPress (a plain click
#     there stays the game's). If the leader is not inside, the first merc
#     inside becomes leader (loc_1148C).
#  2. Portrait frames (HookGroupFrame): loc_333B8 draws the frame of loc_284F0E (loc_3341C, colour
#     0xff) for every merc of the selection; on a change all portraits are drawn again (loc_32EB8,
#     as after an order).
#  3. Left Ctrl + portrait click (guest_group_rctrl from the host) adds or removes that merc, once
#     per press (guest_group_downs); removing the leader makes the next merc leader
#     (HookGroupPortrait). A portrait click without it, a click on a merc on the map, or Escape
#     ends the multi-selection (HookGroupClear; the game's own two-click portrait selection is
#     unchanged).
#  4. Group movement sends every eligible merc toward the clicked point. Shift-click
#     translates their positions around the selection's bounding-box centre.
#  5. Every pass (loc_13490, HookGroupCheck): the selection ends when combat starts or another merc
#     leads.
#  6. Every merc of the selection is drawn in white on the map, as the game draws the merc who gets
#     the orders (HookGroupWhite). The soldier draw of the tactical redraw picks the figure's colour
#     table at loc_167AE: [soldier+0x1AD] set -> table 0x1B; slot < 8 and slot = loc_284F11 ->
#     [soldier+0x17B] + 8 (the white set); otherwise [soldier+0x17B]. The map picture is drawn once
#     and scaled, so this holds in every view and at every zoom level.
#  7. Left Ctrl + F1..F8 adds merc 1..8 to the selection or removes him, as Ctrl + portrait click
#     does (HookGroupFkey, right after the tactical loop's second loc_560F4 call, which returns the
#     scan code of a key without character: F1..F8 are 0x3B..0x42 and would go to loc_136A3 ..
#     loc_13768, the game's "point out / select merc n"). The host says whether the press was made
#     with left Ctrl (guest_group_fkey_ctrl) and numbers the presses (guest_group_fkeys, not
#     counting key repeats), so key repeats and the second key quickSelect queues change nothing.
#     Without Ctrl, or in turn-based combat, the key goes to the game as before.
# (Step 2 once also drew the dotted paths of the others with "Show Paths" on; step 4 took that out
# again, being slow with eight mercs. Only the leader's path is drawn, by the game.)
#
# Every place is one HOST_HOOK line (source\host\host-hook.h) and the jump after it; the label
# group_overlay stays (patch-zoomflicker.ps1 anchors on "call group_overlay"), and so does the
# extern of _guest_group_rctrl (patch-portrait-sight.ps1 reads it). zoom_unscale (patch-zoomfar.ps1)
# is exported to C as _group_zoom_unscale.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $needle = $needle.Replace("`r`n", "`n"); $replacement = $replacement.Replace("`r`n", "`n")
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "Group patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

if ($source.Contains("HOST_HOOK HookGroupDrag")) { throw 'Group patch: already applied.' }
if (!$source.Contains("`nzoom_unscale:`n")) { throw 'Group patch: patch-zoomfar.ps1 is not applied.' }

# In turn-based combat, continue the ordinary movement input path without a modal warning.
$allMoveCombat = "cmp byte [loc_92DCB], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_1D086`nmov eax, loc_9924F`nACTION_CALL`ncall loc_27D24`nACTION_CALL`ncall loc_67C68`nACTION_UNCONDITIONAL_JUMP`njmp loc_1D2B3`nloc_1D086:`n"
Swap 'ignore ALL-MOVE in combat' $allMoveCombat "cmp byte [loc_92DCB], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njnz near loc_1D0DE`nloc_1D086:`n"

# 1. Rubber band while the button is held, selection on release.
Swap 'drag' "loc_1D0DE:`ncmp byte [loc_92DE0], 0x0`n" "loc_1D0DE:`nHOST_HOOK HookGroupDrag`njnz near loc_1D1D3`ncmp byte [loc_92DE0], 0x0`n"
Swap 'release' "mov [loc_284F1D], ah`ntest cl, cl`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_1D233`n" `
    "mov [loc_284F1D], ah`nHOST_HOOK HookGroupRelease`njnz near loc_1D2B3`ntest cl, cl`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_1D233`n"
Swap 'overlay' "call zoom_snapshot`nloc_17B22:`n" "call zoom_snapshot`ncall group_overlay`nloc_17B22:`n"
# The sector overview (view mode 0, loc_23B4C) puts its picture into the frame at loc_2446A: the band too.
Swap 'overview overlay' "loc_2446A:`nACTION_CALL`ncall loc_52AE0`nloc_2446F:`n" "loc_2446A:`nACTION_CALL`ncall loc_52AE0`ncall group_overlay`nloc_2446F:`n"
$blockedTerrain = "cmp byte [eax+loc_93C4C], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_1ECFD`ncmp eax, 0x54`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_1ECFD`ncmp eax, 0x5f`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_1ECFD`ncmp eax, 0x6a`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_1ECFD`nloc_1DBE1:"
Swap 'blocked terrain drag' $blockedTerrain ($blockedTerrain.Replace('near loc_1ECFD', 'near group_blocked_drag'))
# A press under the "no" pointer (0xb5) in loc_1D9B8 sets pointer 0x94 and returns without loc_1CFEC: the band there.
Swap 'no-pointer press' "cmp eax, 0xb5`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_1DDD5`n" "cmp eax, 0xb5`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_1DDD5`nHOST_HOOK HookGroupNoPress`njnz near loc_1ECFD`n"
# 2. Portrait frames.
# The portrait face is flipped to its options when +0x17f is 1.
Swap 'flipped portrait frame' "loc_333B8:`npush edx`nmov edx, eax`n" "loc_333B8:`npush edx`nmov edx, eax`ncmp byte [eax+0x17f], 0x1`nje near loc_33417`n"
Swap 'portrait frame' "mov al, [loc_284F0E]`ncmp al, [edx+0x17a]`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_333ED`n" `
    "mov al, [loc_284F0E]`ncmp al, [edx+0x17a]`nACTION_CONDITIONAL_JUMP_FORWARD`njnz group_frame`n"
# Keep the native hover timer running while the selected merc walks. Preserve
# the live route around the hover-only calls in the tactical view and overview.
$tacticalHover = "loc_1DA8C:`ncmp byte [esi+0x1b8], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_1DAAD`n"
Swap 'tactical walking hover' $tacticalHover ($tacticalHover + "HOST_HOOK HookGroupWalkingHover`njc near loc_1DAAD`n")
$overviewHover = "loc_246C9:`ncmp byte [esi+0x1b8], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_246E4`n"
Swap 'overview walking hover' $overviewHover ($overviewHover + "HOST_HOOK HookGroupWalkingHover`njc near loc_246E4`n")
$hoverCall = "mov eax, esi`nACTION_CALL`ncall loc_1D32C`n"
$preserveHoverRoute = "mov eax, esi`nHOST_HOOK HookGroupHoverRouteBegin`nACTION_CALL`ncall loc_1D32C`nHOST_HOOK HookGroupHoverRouteEnd`n"
Swap 'tactical hover calculation' ("loc_1E8E5:`n" + $hoverCall) ("loc_1E8E5:`n" + $preserveHoverRoute)
Swap 'overview hover calculation' ($hoverCall + "mov edx, [esi+0x1a2]`n") ($preserveHoverRoute + "mov edx, [esi+0x1a2]`n")
# At loc_1A22B JA releases the old occupancy before committing the new tile.
# The path glyph is byte 7 of the old map tile. Other walkers can cross this
# preview, so only the selected merc consumes it.
$leaveTile = "loc_1A22B:`nmov eax, [esi+0x112]`nsar eax, 0x10`n"
Swap 'consume walked footprint' $leaveTile ($leaveTile + @"
push ecx
movzx ecx, byte [loc_284F11]
cmp ecx, 8
jae group_leave_footprint_done
cmp esi, [loc_100958+ecx*4]
jne group_leave_footprint_done
cmp eax, 3136
jae group_leave_footprint_done
cmp ax, di
je group_leave_footprint_done
mov byte [loc_100A1F+eax*8], 0
; A hover path to a different tile can diverge from the route being walked.
; Refresh it from the new position on the next hover pass.
cmp dword [loc_229DF4], 0
je group_leave_footprint_done
cmp dword [loc_229DD8], 0
jne group_leave_footprint_done
cmp dword [loc_229DD4], 0
jne group_leave_footprint_done
mov ecx, [loc_229D2C]
cmp ecx, 3136
jae group_leave_footprint_done
cmp cx, [esi+0x120]
je group_leave_footprint_done
pushad
push ecx
xor eax, eax
call loc_1D8B8
pop dword [loc_229D2C]
mov dword [loc_229DD4], 10
popad
group_leave_footprint_done:
pop ecx

"@)
# 3. Portrait click, map click on a merc, Escape, and the check every pass.
Swap 'portrait click' "loc_11B18:`nmov edx, [esp+0xd]`n" "loc_11B18:`nHOST_HOOK HookGroupPortrait`njnz near loc_11B29`nmov edx, [esp+0xd]`n"
Swap 'map click on a merc' "mov eax, ecx`nACTION_CALL`ncall loc_1148C`ntest eax, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_1DD9F`n" `
    "mov eax, ecx`nHOST_HOOK HookGroupClear`nACTION_CALL`ncall loc_1148C`ntest eax, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_1DD9F`n"
Swap 'escape' "loc_13FF3:`nxor eax, eax`nmov al, [loc_284F11]`n" "loc_13FF3:`nHOST_HOOK HookGroupEscape`nxor eax, eax`nmov al, [loc_284F11]`n"
Swap 'every pass' "loc_13490:`ncall zoom_tick`n" "loc_13490:`nHOST_HOOK HookGroupCheck`ncall zoom_tick`n"
# Keep the requested tile across the native initial search. On failure, a
# formation order can retry before returning to the native move handler.
Swap 'formation isolated movement goal' "mov [loc_229DF0], ebp`nACTION_CALL`ncall loc_40810`ntest eax, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_1D5EE`n" @"
mov [loc_229DF0], ebp
HOST_HOOK HookMoveIsolated
jc group_try_formation_fallback
push edx
ACTION_CALL
push dword 0
call group_walk_route
pop edx
test eax, eax
jnz group_route_accepted
group_try_formation_fallback:
mov eax, edi
HOST_HOOK HookGroupFormationRetry
jc near loc_1D35E
jmp near loc_1D5EE
group_route_accepted:

"@
Swap 'formation order goal after preview' "call loc_1D32C`ntest eax, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njle loc_1C887`n" `
    "call loc_1D32C`ncall group_store_order_goal`ntest eax, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njle loc_1C887`n"
Swap 'formation order goal after commit' "call loc_1D32C`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_1C937`n" `
    "call loc_1D32C`ncall group_store_order_goal`nHOST_HOOK HookMoveRejectNoRoute`njc near loc_1CAC0`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_1C937`n"
# 4. Group move after the leader's order.
# Match only the current group member's destination check or initial order. JA's 16-bit goal
# at [esp+0x44] leaves byte 0x46 free in its 0x48-byte search frame.
# Bridge alternatives and later walking replans use the normal timer cadence.
Swap 'destination probe route tag' "mov [esp+0x44], dx`nmov [esp+0x40], ebx`nmov edx, [esp+0x28]`n" @'
mov [esp+0x44], dx
mov [esp+0x40], ebx
mov byte [esp+0x46], 0
cmp ebx, 1
ja group_route_tagged
cmp eax, [_guest_group_route_soldier]
jne group_route_tagged
cmp dx, [_guest_group_route_goal]
jne group_route_tagged
mov byte [esp+0x46], 1
group_route_tagged:
mov edx, [esp+0x28]

'@
# Every expanded neighbor still polls the timer. The bounded (511-node)
# sorted-list scan within an insertion needs no additional polls.
Swap 'destination probe priority scan' "test ecx, ecx`nACTION_CONDITIONAL_JUMP_BACKWARD`njnz loc_40E31`n" `
    "cmp byte [esp+0x46], 0`njne group_probe_priority_next`nACTION_CONDITIONAL_JUMP_BACKWARD`ngroup_probe_priority_next:`ntest ecx, ecx`njnz loc_40E31`n"
Swap 'destination probe tie scan' "ACTION_UNCONDITIONAL_JUMP`njmp loc_40E5D`n" `
    "cmp byte [esp+0x46], 0`njne loc_40E5D`nACTION_UNCONDITIONAL_JUMP`njmp loc_40E5D`n"
foreach ($anchor in @("loc_19914:`nmov ebx, 0x1`nmov eax, ecx`n",
                      "mov edx, [ecx+0x122]`nmov eax, ecx`nsar edx, 0x10`n",
                      "mov edx, [esi+0x122]`nmov eax, esi`nsar edx, 0x10`n")) {
    Swap 'formation walking replan' ($anchor + "ACTION_CALL`ncall loc_40810`n") `
        ($anchor + "ACTION_CALL`npush dword 1`ncall group_walk_route`n")
}
Swap 'dry bridge filter' "loc_40B32:`nmov dx, [ebx*2+loc_108258]`n" `
    "loc_40B32:`ncmp word [esp+0x40], 0x6164`nje group_dry_route`ncmp word [esp+0x40], 0x6166`njne group_read_tile_cost`ngroup_dry_route:`ncmp byte [ebx*8+loc_100A18], 108`njb group_read_tile_cost`ncmp byte [ebx*8+loc_100A19], 28`nje group_read_tile_cost`ncmp byte [ebx*8+loc_100A19], 31`njne near loc_40F97`ngroup_read_tile_cost:`nmov dx, [ebx*2+loc_108258]`n"
# A diagonal movement animation touches the two orthogonal neighbours. A
# congestion replan must clear both, or JA refuses the same first step again.
Swap 'clear congestion corners' "loc_40B32:`ncmp word [esp+0x40], 0x6164`n" @'
loc_40B32:
cmp word [esp+0x40], 0x6165
je group_check_corners
cmp word [esp+0x40], 0x6166
jne group_corners_clear
group_check_corners:
mov eax, [esp+0x30]
test al, 1
jz group_corners_clear
mov edx, [esp+0x20]
test al, 4
lea eax, [edx+1]
jz group_pick_other_corner
sub eax, 2
group_pick_other_corner:
sub edx, eax
add edx, ebx
mov al, [eax*8+loc_100A1D]
and al, 0x7f
cmp al, 48
jb near loc_40F97
mov al, [edx*8+loc_100A1D]
and al, 0x7f
cmp al, 48
jb near loc_40F97
group_corners_clear:
cmp word [esp+0x40], 0x6164

'@
Swap 'same-order walkers' "mov edx, 0x4e20`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_40B8A`n" `
    "cmp word [esp+0x40], 0x6165`nje near loc_40F97`ncmp word [esp+0x40], 0x6166`nje near loc_40F97`ncmp eax, 8`njae group_occupied_tile`ncmp byte [esp+0x46], 0`nje group_bridge_occupant`nbt dword [_guest_group_route_walkers], eax`njc loc_40B70`ngroup_bridge_occupant:`ncmp word [esp+0x40], 0x6164`njne group_occupied_tile`nbt dword [_guest_group_bridge_walkers], eax`njc loc_40B70`ngroup_occupied_tile:`nmov edx, 0x4e20`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_40B8A`n"
# Prefer a clear approach to each formation position while retaining the
# option of passing through a reserved position in a narrow passage.
Swap 'formation endpoint traversal cost' "loc_40C9A:`nmov esi, [esp+0x1c]`n" @"
loc_40C9A:
mov esi, [esp+0x1c]
cmp byte [esp+0x46], 0
je group_endpoint_cost_done
cmp bx, [esp+0x44]
je group_endpoint_cost_done
cmp byte [_guest_group_reserved+ebx], 0
je group_endpoint_cost_done
add esi, 1600
group_endpoint_cost_done:

"@
Swap 'confirm dry route crosses a bridge' "jz loc_4109A`nxor edi, edi`n" `
    "jz loc_4109A`ncmp word [esp+0x40], 0x6164`njne group_store_route`nHOST_HOOK HookGroupBridgeResult`njnc near loc_410A9`ngroup_store_route:`nxor edi, edi`n"
# loc_1A108 already consumed the first direction when its pixel interpolation
# hit the blocker. Carry that consumed step into the replacement route.
# The native arrival validator asks for a cost-only search. After a bridge
# order, use a cost-only dry route that cannot pass parked teammates.
Swap 'dry arrival probe' "jz loc_7263E`nmov eax, ecx`nxor ebx, ebx`n" @"
jz loc_7263E
mov eax, ecx
xor ebx, ebx
cmp byte [_guest_group_dry_arrival_probe], 0
je group_arrival_probe_mode
mov ebx, 0x6168
group_arrival_probe_mode:

"@
Swap 'dry arrival water' "cmp word [esp+0x40], 0x6166`njne group_read_tile_cost`n" `
    "cmp word [esp+0x40], 0x6166`nje group_dry_route`ncmp word [esp+0x40], 0x6168`njne group_read_tile_cost`n"
Swap 'dry arrival occupants' "cmp word [esp+0x40], 0x6165`nje near loc_40F97`n" `
    "cmp word [esp+0x40], 0x6168`nje near loc_40F97`ncmp word [esp+0x40], 0x6165`nje near loc_40F97`n"
Swap 'dry arrival corners' "cmp word [esp+0x40], 0x6165`nje group_check_corners`n" `
    "cmp word [esp+0x40], 0x6168`nje group_check_corners`ncmp word [esp+0x40], 0x6165`nje group_check_corners`n"
Swap 'dry arrival does not store a path' "cmp word [esp+0x40], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_4109A`n" `
    "cmp word [esp+0x40], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_4109A`ncmp word [esp+0x40], 0x6168`nje loc_4109A`n"
Swap 'dry bridge water entry' "jz near loc_1A44D`nmov eax, edi`n" @"
jz near loc_1A44D
cmp byte [edi*8+loc_100A18], 108
jb group_step_allowed
cmp byte [edi*8+loc_100A19], 28
je group_step_allowed
cmp byte [edi*8+loc_100A19], 31
je group_step_allowed
HOST_HOOK HookGroupDryStep
jnc group_step_allowed
mov eax, [esp+4]
mov [esi+0x116], ax
mov eax, [esp]
mov [esi+0x118], ax
mov eax, esi
mov edx, 1
ACTION_CALL
call loc_197D8
jmp near loc_1A454
group_step_allowed:
mov eax, edi

"@
Swap 'identify an in-flight collision' "mov [esi+0x19f], cl`nACTION_CALL`ncall loc_19818`n" `
    "mov [esi+0x19f], cl`nACTION_CALL`ncall loc_19818`ngroup_interpolating_return:`n"
Swap 'blocked group step' "loc_19929:`nmov eax, [ecx+0x122]`n" `
    "loc_19929:`nHOST_HOOK HookGroupWaitForGoal`njnc group_blocked_native`njnz near loc_19A67`ncmp dword [esp+8], group_interpolating_return`njne near loc_19A60`ninc byte [ecx+0x1af]`ndec word [ecx+0xd4]`njmp near loc_19A60`ngroup_blocked_native:`nmov eax, [ecx+0x122]`n"
Swap 'occupied group endpoint' "cmp eax, 0x3`nACTION_CONDITIONAL_JUMP_FORWARD`njge loc_1EFCB`n" `
    "cmp eax, 0x3`nACTION_CONDITIONAL_JUMP_FORWARD`njge loc_1EFCB`nHOST_HOOK HookGroupOccupiedDestination`njc near loc_1F0E7`njz loc_1EFCB`n"
Swap 'departing teammate at destination' "loc_1C778:`nmov eax, [esp+0x8]`nACTION_CALL`ncall loc_23538`n" `
    "loc_1C778:`nmov eax, [esp+0x8]`nACTION_CALL`ncall group_order_standable`n"
Swap 'honor cancelled group confirmation' "jnz loc_1C89C`nmov dl, [ebp+0x17a]`n" `
    "jnz loc_1C89C`nmov byte [_guest_group_cancelled], 1`nmov dl, [ebp+0x17a]`n"
Swap 'group move' "mov eax, ebp`nACTION_CALL`ncall loc_1C608`ncmp eax, 0x1`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_1D2B3`ncmp eax, [esp+0x4]`n" `
    "mov eax, ebp`nACTION_CALL`nHOST_HOOK HookGroupBeginMove`ncall loc_1C608`nHOST_HOOK HookGroupMove`ncmp eax, 0x1`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_1D2B3`ncmp eax, [esp+0x4]`n"
# 6. Figure colour of the others in the selection (bl = slot below 8).
Swap 'figure colour' "cmp bl, [loc_284F11]`njnz loc_167CE`nmov bl, [esi+0x17b]`nadd bl, 0x8`n" `
    "cmp bl, [loc_284F11]`njz group_white_set`nHOST_HOOK HookGroupWhite`njz loc_167CE`ngroup_white_set:`nmov bl, [esi+0x17b]`nadd bl, 0x8`n"
# The scan identifies the physical key even when the keyboard layout returns
# a dead key. Consume the pending scan byte left by loc_560F4 in that case.
Swap 'select all tactical key' "loc_1355B:`ntest al, al`n" @"
loc_1355B:
cmp byte [loc_9B6A1+3], 0x29
jne group_standard_key
test byte [loc_9B6A1], 0xf
jnz group_standard_key
mov byte [loc_96349], 0
HOST_HOOK HookGroupSelectAll
jmp loc_1409B
group_standard_key:
test al, al

"@
# 7. Left Ctrl + F1..F8.
Swap 'F-key hook' "call loc_560F4`ncmp al, 0x57`njz near saves_key_save`n" "call loc_560F4`nHOST_HOOK HookGroupFkey`njnz near loc_1409B`ncmp al, 0x57`njz near saves_key_save`n"

# loc_1EF34 is the walking replan. Skip just the repeated voice queue, then
# run the usual action cleanup for every merc whose path failed.
Swap 'group blocked voice' "push 0x1`nmov ecx, loc_903AC`nmov ebx, 0x40`nmov edx, 0xd`nmov eax, esi`nACTION_CALL`ncall loc_299B8`n" @"
HOST_HOOK HookGroupBlockedVoice
jc group_blocked_voice_done
push 0x1
mov ecx, loc_903AC
mov ebx, 0x40
mov edx, 0xd
mov eax, esi
ACTION_CALL
call loc_299B8
group_blocked_voice_done:

"@

$hooks = 'HookGroupSelectAll', 'HookGroupDrag', 'HookGroupRelease', 'HookGroupBlockedDrag', 'HookGroupNoPress', 'HookGroupOverlay', 'HookGroupFrame', 'HookGroupPortrait', 'HookGroupClear', 'HookGroupEscape',
    'HookGroupCheck', 'HookGroupMove', 'HookGroupBlockedVoice', 'HookGroupPace', 'HookMoveIsolated', 'HookMoveRejectNoRoute', 'HookGroupFormationRetry', 'HookGroupWhite', 'HookGroupFkey', 'HookGroupBeginMove', 'HookGroupBridgeRoute', 'HookGroupBridgeResult', 'HookGroupWaitForGoal', 'HookGroupOccupiedDestination', 'HookGroupDryStep', 'HookGroupWalkingHover', 'HookGroupHoverRouteBegin', 'HookGroupHoverRouteEnd'
$head = "extern _guest_group_rctrl`nextern _guest_group_bridge_walkers`nextern _guest_group_route_soldier`nextern _guest_group_route_goal`nextern _guest_group_route_walkers`nextern _guest_group_reserved`nextern _guest_group_dry_arrival_probe`nextern _guest_group_cancelled`n" + (($hooks | ForEach-Object { "extern _$_" }) -join "`n") + "`n`n"

$tail = @"

; ---- patch-group.ps1: multi-selection outside turn-based combat (host-mods-group.c) ----
; Only a member of this group who has a different destination may vacate an
; occupied endpoint. During order validation, still check its native terrain.
group_order_standable:
cmp ebp, [_guest_group_route_soldier]
jne loc_23538
cmp ax, [_guest_group_route_goal]
jne loc_23538
push ecx
movzx ecx, byte [eax*8+loc_100A1D]
and ecx, 0x7f
cmp ecx, 8
jae group_stand_normal
bt dword [_guest_group_route_walkers], ecx
pop ecx
jc _group_terrain_standable
jmp loc_23538
group_stand_normal:
pop ecx
jmp loc_23538
global _group_terrain_standable
_group_terrain_standable:
push ebx
push ecx
push edx
mov edx, eax
movzx eax, byte [edx*8+loc_100A19]
movzx ecx, byte [eax+loc_108158]
jmp loc_23580
; loc_1C608 keeps its requested tile at esp+8, below this return address.
group_store_order_goal:
cmp ebp, [_guest_group_route_soldier]
jne group_order_goal_done
push eax
movzx eax, word [_guest_group_route_goal]
mov [esp+0x10], eax
pop eax
group_order_goal_done:
ret
group_walk_route:
push edx
push eax
call loc_40810
test eax, eax
jz group_walk_done
; Stack at hook: soldier, goal, return address, caller's replan flag.
HOST_HOOK HookGroupBridgeRoute
group_walk_done:
add esp, 8
ret 4
group_blocked_drag:
HOST_HOOK HookGroupBlockedDrag
jmp loc_1ECFD
; After the tactical redraw has put the map into the frame: the band.
group_overlay:
HOST_HOOK HookGroupOverlay
ret
; In loc_333B8 for a portrait that is not loc_284F0E (edx = soldier, pushed edx on the stack):
; the yellow frame for a merc of the selection, else the game's own way.
group_frame:
HOST_HOOK HookGroupFrame
jz loc_333ED
pop edx
ret
"@
[IO.File]::WriteAllText($Path, $head + $source + $tail.Replace("`r`n", "`n") + "`n", [Text.Encoding]::ASCII)
Add-Content -LiteralPath (Join-Path $PSScriptRoot '..\..\temp\out\ja.asm') -Encoding ascii -Value @('global _group_zoom_unscale', '_group_zoom_unscale equ zoom_unscale')
