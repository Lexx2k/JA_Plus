# Aim cursor over enemies (docs\auto-aim-cursor.md): while the pointer rests on an enemy the player's
# side sees, the tactical pointer switches from move to attack mode, and back when it leaves him. A
# mode the player set with the right click is kept. The logic is in source\host\host-mods-autoaim.c:
#   HookAutoAim        start of the "no button held" branch (loc_1E436) of the map pointer handler
#                      loc_1D9B8, before the branch reads the mode;
#   HookAutoAimToggle  the right click's mode step in the same handler (cl = mode, "inc" follows).
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookAutoAim')) { throw 'Auto aim patch: already applied.' }

function Swap([string]$what, [string]$needle, [string]$replacement) {
    $first = $script:source.IndexOf($needle, [StringComparison]::Ordinal)
    if ($first -lt 0 -or $script:source.IndexOf($needle, $first + 1, [StringComparison]::Ordinal) -ge 0) {
        throw "Auto aim patch: '$what' must match exactly once."
    }
    $script:source = $script:source.Remove($first, $needle.Length).Insert($first, $replacement)
}

# Let the original held-Ctrl handler enter and restore hand mode even without a key event.
Swap 'held hand modifier' "loc_140E6:`nmov ax, [loc_22A46C]`n" "loc_140E6:`nmov ax, [loc_22A46C]`nHOST_HOOK HookHandModifier`n"
$source = "extern _HookHandModifier`n" + $source
# Only pointer hit testing ignores the squad member. The world occupancy stays intact.
Swap 'hand ground target' "call loc_23944`nmov [esp+0x18], al`nmov eax, edi`nACTION_CALL`ncall loc_23760" @"
call loc_23944
cmp byte [loc_284F1B], 3
jne hand_target_ready
cmp al, 8
jae hand_target_ready
mov al, 0x40
hand_target_ready:
mov [esp+0x18], al
mov eax, edi
ACTION_CALL
call loc_23760
"@

# An empty-hand order is resolved on the action frame, possibly after walking
# to the tile. Use the actor and order recorded there, independent of live Ctrl.
Swap 'resolve ground before squad interaction' "loc_3D087:" @"
loc_3D087:
cmp byte [esi+0x17a], 8
jae hand_resolve_occupant
cmp byte [esp+0x18], 0xff
jne hand_resolve_occupant
cmp byte [esp], 8
jb loc_3D0C8
hand_resolve_occupant:
"@
# Native tile checks have now resolved reachability, items, and structures.
# If the tile supplies no action, resume the original squad interaction.
Swap 'fallback to squad interaction' "loc_3D29A:" @"
loc_3D29A:
cmp byte [esp], 8
jae hand_resolve_ground
cmp byte [esp+0x1c], 0xff
jne hand_resolve_ground
cmp byte [esp+0x10], 0
jne hand_resolve_ground
cmp byte [esp+0x8], 0
je hand_resolve_occupant
hand_resolve_ground:
"@

Swap 'no-button branch' "loc_1E436:`nxor dh, dh`nmov [loc_284F05], dh`n" "loc_1E436:`nHOST_HOOK HookAutoAim`nxor dh, dh`nmov [loc_284F05], dh`n"
Swap 'right click mode step' "jl loc_1E401`nmov al, cl`ninc al`n" "jl loc_1E401`nHOST_HOOK HookAutoAimToggle`nmov al, cl`ninc al`n"
$source = "extern _HookAutoAim`nextern _HookAutoAimToggle`n" + $source
Swap 'look key' "loc_13E5E:`nACTION_CALL`ncall loc_29D54" "loc_13E5E:`ntest byte [loc_9B6A1], 3`njnz look_repeat_message`nHOST_HOOK HookLookKey`njmp loc_1409B`nlook_repeat_message:`nACTION_CALL`ncall loc_29D54"
Swap 'keyboard command' "loc_1350E:`nACTION_CALL" "loc_1350E:`nHOST_HOOK HookLookCancel`nACTION_CALL"
Swap 'session exit' "loc_11358:`n" "loc_11358:`nHOST_HOOK HookLookReset`n"
Swap 'load game' "loc_2C8CF:`n" "loc_2C8CF:`nHOST_HOOK HookLookReset`n"
Swap 'turn animation transition' "loc_17FF0:`nxor eax, eax" "loc_17FF0:`nHOST_HOOK HookLookTurnEnd`nxor eax, eax"
$source = "extern _HookLookReset`nextern _HookLookTurnEnd`n" + $source
# Group Look supplies a shared relative aim point just before readying a firearm.
$lookReadyStart = $source.IndexOf("loc_5AA08:`n")
$lookReadyEnd = $source.IndexOf("loc_5AB58:`n", $lookReadyStart)
if ($lookReadyStart -lt 0 -or $lookReadyEnd -lt 0) { throw 'Look ready routine missing' }
$lookReady = $source.Substring($lookReadyStart, $lookReadyEnd - $lookReadyStart)
$lookAngle = "ACTION_CALL`ncall loc_5260C`n"
if ([regex]::Matches($lookReady, [regex]::Escape($lookAngle)).Count -ne 1) { throw 'Look ready angle missing' }
$source = $source.Substring(0, $lookReadyStart) + $lookReady.Replace($lookAngle, "HOST_HOOK HookLookReadyPoint`n$lookAngle") + $source.Substring($lookReadyEnd)
$source = "extern _HookLookReadyPoint`n" + $source
Swap 'map input' "loc_1DAAD:`nmov eax, edi" "loc_1DAAD:`nHOST_HOOK HookLookMap`njc near loc_1EDA2`nmov eax, edi"
# Keep the underlying mode in an extra stack local during a Shift pointer pass.
Swap 'shift pointer frame' "push ebp`nsub esp, 0x1c`nmov edi, eax`nmov ah, 0x1" "push ebp`nsub esp, 0x20`nmov byte [esp+0x1c], 0`nmov edi, eax`nmov ah, 0x1"
Swap 'shift move dispatch' "loc_1DAAD:`nHOST_HOOK HookLookMap" @"
loc_1DAAD:
HOST_HOOK HookShiftMove
jnc shift_move_normal
mov al, [loc_284F1B]
mov [esp+0x1c], al
mov byte [loc_284F1B], 1
mov byte [esp+0x18], 0x40
test byte [loc_229CF4], 1
jnz near loc_1DB69
mov byte [loc_284F05], 0
jmp loc_1E7F0
shift_move_normal:
HOST_HOOK HookLookMap
"@
Swap 'shift click uses movement' "loc_1DBE1:`nxor eax, eax`nmov al, [loc_284F1D]" "loc_1DBE1:`nxor eax, eax`nmov al, [loc_284F1D]`ncmp byte [esp+0x1c], 0`njne loc_1DC92"
Swap 'suppress hover hand during shift' "loc_1EC92:`nxor eax, eax" "loc_1EC92:`ncmp byte [esp+0x1c], 0`njne loc_1ECFD`nxor eax, eax"
Swap 'restore shift pointer frame' "loc_1EDA2:`nadd esp, 0x1c" "loc_1EDA2:`nmov dl, [esp+0x1c]`ntest dl, dl`njz shift_mode_restored`nmov [loc_284F1B], dl`nshift_mode_restored:`nadd esp, 0x20"
$source = "extern _HookShiftMove`n" + $source
Swap 'panel input' "loc_142EA:`nmov bl, 0x40" "loc_142EA:`ntest byte [loc_229CF4], 3`njz look_panel_hover`nHOST_HOOK HookLookCancel`nlook_panel_hover:`nmov bl, 0x40"
$source = "extern _HookLookKey`nextern _HookLookCancel`nextern _HookLookMap`n" + $source
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
