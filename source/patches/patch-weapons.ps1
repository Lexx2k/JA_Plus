# Weapons and armour of added items: own sounds and values, and the Deadly Games behaviour of
# the grenade launcher, the mortar, the saws, the leather vest and the pocketed Ultra Shield.
# Apply after all other patches (it builds on patch-items.ps1 and patch-crouch-fire.ps1).
# Host side: host-mods-weapons.c (tables, sounds, animation data, helper functions).
#
# Every place with logic of its own is one HOST_HOOK line (source\host\host-hook.h), sometimes with
# the conditional jump the former macro made after it; the logic is in the Hook* functions of
# host-mods-weapons.c. What stays in the listing are changed operands and table reads (the fire
# sound lines, WPNNOISEGATE, WPNRELOAD, WXARM, WPNMINSAVE, WPNAPSAVE, the armour and pocket
# tables). The macro WPNCANATTACK stays (a hook line and the return) because
# patch-enemy-launcher-ammo.ps1 anchors on it and uses it; the WX_ field names and _guest_wx are used by
# other patches too.
#
# 1. Per-item record guest_wx (16 bytes per item, see host-mods-weapons.c) replaces what the
#    game looked up through "behaves like":
#      - fire sound and volume (was loc_94DDC[like]), also the silencer's volume base
#      - loudness of the shot (loc_92F00[like]) and of the impact (loc_92F21[like])
#      - reload sound (was "item number below 8: pistol sound, else rifle sound")
#    The sound table (85 places at loc_28F010) moves to guest_snd with 128 places; the host puts
#    the wave files of data\sounds behind the game's own 85 sounds.
#
# Every snippet must match exactly once.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$Path = (Resolve-Path -LiteralPath $Path).Path
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('_guest_wx')) { throw 'Weapon patch: already applied.' }
if (-not $source.Contains('_guest_like')) { throw 'Weapon patch: apply patch-items.ps1 first.' }
if (-not $source.Contains('HOST_HOOK HookCrouchFrame')) { throw 'Weapon patch: apply patch-crouch-fire.ps1 first.' }

$J = 'ACTION_CONDITIONAL_JUMP_FORWARD'
$U = 'ACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD'
$C = 'ACTION_CALL'
function T([string[]]$lines) { return ($lines -join "`n") + "`n" }
function Swap([string]$what, [string[]]$needle, [string[]]$replacement) {
    $n = T $needle
    $first = $script:source.IndexOf($n, [StringComparison]::Ordinal)
    if ($first -lt 0 -or $script:source.IndexOf($n, $first + 1, [StringComparison]::Ordinal) -ge 0) {
        throw "Weapon patch: '$what' must match exactly once."
    }
    $script:source = $script:source.Remove($first, $n.Length).Insert($first, (T $replacement))
}
function Rename([string]$what, [string]$pattern, [string]$to, [int]$expected) {
    $found = ([regex]::Matches($script:source, $pattern)).Count
    if ($found -ne $expected) { throw "Weapon patch: expected $expected references to $what, found $found." }
    $script:source = [regex]::Replace($script:source, $pattern, $to)
}

# ---- 1. sounds and values ------------------------------------------------------------------

# Sound table: address and size per sound; one loop reads the size of the place before.
Rename 'the sound table (address)' 'loc_28F010\b' '_guest_snd+0x8' 3
Rename 'the sound table (size)' 'loc_28F014\b' '_guest_snd+0xc' 2
Rename 'the sound table (size of the place before)' 'loc_28F00C\b' '_guest_snd+0x4' 1

# Select the DG shutter at JA's successful 35mm photo sound call.
Swap '35mm camera shutter' @('mov eax, 0x2c', $C, 'call loc_5CB34', 'cmp byte [loc_1163BD], 0x0') `
    @('mov eax, 0x2c', 'HOST_HOOK HookWpnCameraSound', $C, 'call loc_5CB34', 'cmp byte [loc_1163BD], 0x0')

# Shot (loc_58DE4): which sound, how loud.
Swap 'fire sound: does the weapon have one' @('mov al, [esi+0x1f5]', 'ITEMCMP eax, 0x11', $J, 'jge near loc_59217') `
    @('mov al, [esi+0x1f5]', 'HOST_HOOK HookWpnFireGate', $J, 'jae near loc_59217')
Swap 'fire sound: silencer volume' @('sub edx, ebx', 'ITEMLIKE eax', 'mov al, [eax+loc_92F00]') `
    @('sub edx, ebx', 'shl eax, 0x4', 'mov al, [eax+_guest_wx+0x2]')
Swap 'fire sound: sound and volume' @('loc_591EB:', 'ITEMLIKE eax', 'lea edx, [eax*2+0x0]', 'xor eax, eax', 'mov al, [edx+loc_94DDC]', 'cmp eax, 0x63', $J, 'jge loc_59217', 'mov ecx, 0x1', 'mov ebx, [edx+loc_94DDA]', 'mov edx, 0x2b11', 'sar ebx, 0x18') `
    @('loc_591EB:', 'shl eax, 0x4', 'lea edx, [eax+_guest_wx]', 'xor eax, eax', 'mov al, [edx]', 'cmp eax, 0x63', $J, 'jge loc_59217', 'mov ecx, 0x1', 'movsx ebx, byte [edx+0x1]', 'mov edx, 0x2b11')

# Loudness of the shot for those who hear it (loc_56DD4).
Swap 'shot noise: does the weapon make one' @('mov al, [esi+0x1f5]', 'ITEMCMP eax, 0xe', $J, 'jg loc_56E65') `
    @('mov al, [esi+0x1f5]', 'WPNNOISEGATE', $J, 'jb loc_56E65')
Swap 'shot noise: how loud' @('mov dl, [esi+0x3]', 'ITEMLIKE eax', 'mov al, [eax+loc_92F00]') `
    @('mov dl, [esi+0x3]', 'shl eax, 0x4', 'mov al, [eax+_guest_wx+0x2]')

# Loudness of the impact (loc_5713C): of the projectile, which for a launcher or mortar is the
# item that was loaded into it.
Swap 'impact noise' @('ITEMCMP eax, 0x21', $J, 'jge loc_57179', 'xor ecx, ecx', 'ITEMTAB mov, cl, eax, [eax+loc_92F21]') `
    @('HOST_HOOK HookWpnProj', 'shl eax, 0x4', 'cmp byte [eax+_guest_wx+0x3], 0xff', $J, 'jz loc_57179', 'xor ecx, ecx', 'mov cl, [eax+_guest_wx+0x3]')

# Reload sound (clip loaded by the reload action, and by dropping a clip on the gun).
Swap 'reload sound 1' @('mov eax, 0xe', 'loc_40136:') @('mov eax, 0xe', 'loc_40136:', 'movzx eax, byte [esi]', 'WPNRELOAD')
Swap 'reload sound 2' @('mov eax, 0xe', 'loc_54299:') @('mov eax, 0xe', 'loc_54299:', 'imul eax, [esp+0x4], 0xc', 'movzx eax, byte [esi+eax]', 'WPNRELOAD')

# ---- 2. grenade launcher and mortar (guest_wx "fires" 1 and 2) -------------------------------
# Deadly Games: the launcher is a gun whose bullet is the grenade attached to it; the mortar is
# a throw of the shell attached to it. The loc_ numbers in the comments are Deadly Games functions.

# Explosion kind of the attack comes from the attached item (DG loc_65484).
Swap 'explosion kind when an attack starts' @('loc_5AC9F:', 'xor eax, eax', 'mov al, [esi]', $C, 'call loc_5AB78', 'mov [esi+0x1c9], al') `
    @('loc_5AC9F:', 'HOST_HOOK HookWpnKindEsi', 'mov [esi+0x1c9], al')
Swap 'explosion kind (loc_5ABCC)' @('loc_5ABCC:', 'push edx', 'mov edx, eax', 'xor eax, eax', 'mov al, [edx]', $C, 'call loc_5AB78', 'mov [edx+0x1c9], al') `
    @('loc_5ABCC:', 'push edx', 'mov edx, eax', 'HOST_HOOK HookWpnKindEdx', 'mov [edx+0x1c9], al')

# After the shot (DG loc_62424): an enemy's launcher is handled like a throw; wear is one point
# half the time; the attached item becomes the projectile and leaves the weapon; the weapon's
# own count stays.
Swap 'after the shot: enemies' @('cmp eax, 0x95', $J, 'jnz near loc_592F2', 'loc_59248:') @('HOST_HOOK HookWpnIsThrow', $J, 'jnz near loc_592F2', 'loc_59248:')
Swap 'after the shot: wear' @('add eax, eax', 'ITEMCMP ebx, 0xe', $J, 'jg loc_59273') @('add eax, eax', 'HOST_HOOK HookWpnWear', $J, 'jg loc_59273')
Swap 'after the shot: projectile' @('loc_59273:', 'xor edx, edx', 'mov al, [esi+0x2]') @('loc_59273:', 'HOST_HOOK HookWpnLaunched', 'jnz near loc_592A8', 'xor edx, edx', 'mov al, [esi+0x2]')

# A dud lies on the ground as the item that was fired, not as the weapon (DG loc_5F878).
Swap 'dud 1' @('mov edx, edi', 'mov bl, [esi+0x1f5]', 'mov ecx, [esi+0x1e1]') @('mov edx, edi', 'mov bl, [esi+0x1f5]', 'HOST_HOOK HookWpnProjB', 'mov ecx, [esi+0x1e1]')
Swap 'dud 2' @('mov edx, eax', 'mov bl, [esi+0x1f5]', 'push ebp', 'mov ecx, [esi+0x1e1]') @('mov edx, eax', 'mov bl, [esi+0x1f5]', 'HOST_HOOK HookWpnProjB', 'push ebp', 'mov ecx, [esi+0x1e1]')

# "Can this soldier attack": not when nothing is loaded (DG loc_616BD; result -6).
Swap 'can attack: loaded' @('loc_58544:', 'xor eax, eax', 'mov al, [ebx+0x1f3]') @('loc_58544:', 'WPNCANATTACK', 'xor eax, eax', 'mov al, [ebx+0x1f3]')
# Click on a target and the throw branch of "use item": "Weapon not loaded!" (DG loc_27063, loc_64CBE).
Swap 'click: loaded' @('loc_1DE9D:', 'cmp byte [esi+0x1], 0x0') @('loc_1DE9D:', 'HOST_HOOK HookWpnSayLoaded', 'jnz near loc_1ECFD', 'cmp byte [esi+0x1], 0x0')
Swap 'use item, throw branch: loaded' @('loc_5A563:', 'mov ebx, 0x1', 'mov edx, edi') @('loc_5A563:', 'HOST_HOOK HookWpnSayLoaded', 'jnz near loc_5A1E7', 'mov ebx, 0x1', 'mov edx, edi')
# Cursor: the "cannot" cursor while nothing is loaded (DG loc_2484C).
Swap 'cursor: remember the soldier' @('loc_1C39C:', 'push ebx', 'push edx', 'mov ebx, eax') @('loc_1C39C:', 'push ebx', 'push edx', 'mov ebx, eax', 'mov [_guest_wpn_scratch], eax')
Swap 'cursor: loaded' @('loc_1C410:', 'xor eax, eax', 'mov al, dl') @('loc_1C410:', 'HOST_HOOK HookWpnCursor', 'jz near loc_1C42C', 'xor eax, eax', 'mov al, dl')
# A powered tool keeps its own item use, but the original stab handlers do the player action.
Swap 'powered tool: cursor action' @('mov al, [ebx*4+_guest_items+0x0]', 'mov [loc_284F1D], al') @('mov al, [ebx*4+_guest_items+0x0]', 'HOST_HOOK HookWpnPoweredAsStab', 'mov [loc_284F1D], al')
Swap 'powered tool: attack click' @('mov al, [eax*4+_guest_items+0x0]', 'and eax, 0xff', 'cmp eax, 0x92', $J, 'jz loc_1DE9D') @('mov al, [eax*4+_guest_items+0x0]', 'HOST_HOOK HookWpnPoweredAsStab', 'and eax, 0xff', 'cmp eax, 0x92', $J, 'jz loc_1DE9D')
Swap 'powered tool: attack cost' @('mov al, [eax*4+_guest_items+0x0]', 'cmp al, 0xffffff95', $J, 'jb loc_56346') @('mov al, [eax*4+_guest_items+0x0]', 'HOST_HOOK HookWpnPoweredAsStab', 'cmp al, 0xffffff95', $J, 'jb loc_56346')
Swap 'powered tool: AP preview' @('loc_59BAF:', 'cmp eax, 0x96') @('loc_59BAF:', 'HOST_HOOK HookWpnPoweredAsStab', 'cmp eax, 0x96')
# Substitute the cursor at the two map overlay draws, including the out-of-range flash.
# The native sprite call pops the y argument, so the handled branch does the same.
Swap 'powered tool: map cursor' @('mov ecx, esi', 'mov edx, [edi*4+loc_A92BC]', 'call loc_52DC8', 'cmp dword [loc_229DEC], 0x0') @('mov ecx, esi', 'mov edx, edi', 'HOST_HOOK HookWpnDrawPoweredCursor', 'jnc powered_cursor_native', 'add esp, 4', 'jmp powered_cursor_done', 'powered_cursor_native:', 'mov edx, [edi*4+loc_A92BC]', 'call loc_52DC8', 'powered_cursor_done:', 'cmp dword [loc_229DEC], 0x0')
Swap 'powered tool: map cursor alternate' @('mov edx, [eax*4+loc_A92BC]', 'mov eax, PIC', 'call loc_52DC8', 'cmp dword [loc_229DEC], 0x0') @('mov edx, eax', 'mov eax, PIC', 'HOST_HOOK HookWpnDrawPoweredCursor', 'jnc powered_cursor_alt_native', 'add esp, 4', 'jmp powered_cursor_alt_done', 'powered_cursor_alt_native:', 'mov edx, [edx*4+loc_A92BC]', 'call loc_52DC8', 'powered_cursor_alt_done:', 'cmp dword [loc_229DEC], 0x0')
# Cursor: out of range also when closer than the item's shortest distance (DG loc_27876).
Swap 'cursor range: shortest distance of the item' @('loc_1ED21:', 'xor edx, edx', 'mov dl, [esi]') @('loc_1ED21:', 'xor edx, edx', 'mov dl, [esi]', 'WPNMINSAVE')
Swap 'cursor range: compare' @('movsx edx, di', 'cmp edx, eax', $J, 'jge loc_1ED98', 'mov byte [loc_955C8], 0x1') @('movsx edx, di', 'HOST_HOOK HookWpnRangeCmp', $J, 'jge loc_1ED98', 'mov byte [loc_955C8], 0x1')

# Launcher: aims at the ground under the target (DG loc_61379 in the line-of-fire test,
# loc_62EE4 for the shot), and its grenade is drawn like a low shot (DG loc_60EDC).
Swap 'line of fire: target height' @('loc_58274:', 'mov eax, 0x3e9', 'mov edx, 0xfa0') `
    @('loc_58274:', 'HOST_HOOK HookWpnLofHeight')
Swap 'shot at a person: target height' @('mov [esi+0xe0], ax', 'mov eax, 0x14', $C, 'call loc_53538') @('mov [esi+0xe0], ax', 'HOST_HOOK HookWpnAimLow', 'jz near loc_5979B', 'mov eax, 0x14', $C, 'call loc_53538')
Swap 'projectile picture height' @('mov [esi+0xf6], ax', 'test cl, cl', $J, 'jz loc_57F6A') @('mov [esi+0xf6], ax', 'HOST_HOOK HookWpnSprite', $J, 'jz loc_57F6A')

# Mortar: range is the item's range without the thrower's strength and health (DG loc_61C48).
Swap 'throw range' @('loc_58AB8:', 'push ebx', 'push ecx', 'and edx, 0xff') @('loc_58AB8:', 'push ebx', 'push ecx', 'and edx, 0xff', 'HOST_HOOK HookWpnFlatRange', 'jnz wpn_flat_range_other', 'pop ecx', 'pop ebx', 'ret', 'wpn_flat_range_other:')
# Mortar: action points of the throw use 13 where a hand throw uses 20 (DG loc_61CA8: 13 and 18).
Swap 'throw action points: which item' @('loc_58B43:', 'mov eax, edx') @('loc_58B43:', 'WPNAPSAVE', 'mov eax, edx')
Swap 'throw action points: factor' @('add eax, eax', 'lea esi, [eax+0x64]') @('add eax, eax', 'lea esi, [eax+0x64]', 'HOST_HOOK HookWpnMortarAp')
# Mortar: chance to hit (DG loc_5F170).
Swap 'throw chance: base' @('sub eax, edx', 'sar eax, 1', 'mov esi, eax', 'mov eax, [edi+0xce]') @('sub eax, edx', 'sar eax, 1', 'mov esi, eax', 'HOST_HOOK HookWpnMortarBase', 'mov eax, [edi+0xce]')
Swap 'throw chance: distance' @('loc_58C6C:', 'mov al, [edi]', 'and eax, 0xff') @('loc_58C6C:', 'HOST_HOOK HookWpnMortarDist', 'ja near loc_58CDF', 'jb near loc_58DDC', 'mov al, [edi]', 'and eax, 0xff')
Swap 'throw chance: injury' @('mov cl, al', 'mov eax, [edi+0x18f]') @('mov cl, al', 'HOST_HOOK HookWpnMortarHalfCl', 'mov eax, [edi+0x18f]')
Swap 'throw chance: low stat' @('and eax, 0xff', 'imul edx, eax', 'mov ebx, 0x64', 'mov eax, edx', 'sar edx, 0x1f', 'idiv ebx', 'sub esi, eax', 'loc_58DC6:') @('and eax, 0xff', 'HOST_HOOK HookWpnMortarHalfEax', 'imul edx, eax', 'mov ebx, 0x64', 'mov eax, edx', 'sar edx, 0x1f', 'idiv ebx', 'sub esi, eax', 'loc_58DC6:')
Swap 'throw chance: condition' @('loc_58DC6:', 'cmp esi, 0x1') @('loc_58DC6:', 'HOST_HOOK HookWpnMortarCond', 'cmp esi, 0x1')
# Mortar: the shell cannot land nearer than 150 or farther than the range (DG loc_62D63).
Swap 'throw: clamp the distance' @('loc_594D7:', 'cmp bx, [esp+0x4]', $J, 'jge near loc_5956C') @('loc_594D7:', 'HOST_HOOK HookWpnThrowClamp', $J, 'jge near loc_5956C')
# Mortar: the shell flies at 4 steps per tick (DG loc_61D8C).
Swap 'throw: speed' @('mov byte [esi+0x1cb], 0x2') @('mov byte [esi+0x1cb], 0x2', 'HOST_HOOK HookWpnSteps')

# DG loc_62922 triples the base miss offset for the active throw-class item before the
# shared routine splits it by direction. Use the weapon in hand, not its loaded projectile.
Swap 'scatter: throw-class multiplier' @('loc_59940:', 'imul ebx, edx', 'cmp byte [esp+0x4], 0x0') `
    @('loc_59940:', 'imul ebx, edx', 'HOST_HOOK HookWpnScatter', 'cmp byte [esp+0x4], 0x0')

# ---- 3. animations ---------------------------------------------------------------------------
# Deadly Games scripts as variants of the game's own states (as the crouch patch does):
# launcher = state 30 (rifle raise) in one script that raises, fires and lowers; mortar = state
# 39 (throw); saws = states 34-37 (knife); machete on vegetation = state 36. Pictures 196-227
# come from the host (guest_wpn_frames, 8 directions x 32).
Swap 'script stepper: frame limit' @('cmp eax, 0xc4') @('cmp eax, 0xe4')
Swap 'soldier drawing: frame limit' @('cmp edi, 0xc4') @('cmp edi, 0xe4')
Swap 'soldier drawing: frame address' @('HOST_HOOK HookCrouchFrame') @('HOST_HOOK HookWpnFrame')
Swap 'script row when a state starts' @('loc_18441:', 'add edx, eax', 'HOST_HOOK HookCrouchRow') @('loc_18441:', 'add edx, eax', 'HOST_HOOK HookCrouchRow', 'HOST_HOOK HookWpnRow')
Swap 'script row for a jump inside a script' @('add edx, eax', 'HOST_HOOK HookCrouchRow', 'mov eax, [esi+0x90]') @('add edx, eax', 'HOST_HOOK HookCrouchRow', 'HOST_HOOK HookWpnRow', 'mov eax, [esi+0x90]')
Swap 'script row of a queued state' @('HOST_HOOK HookCrouchRowQueued') @('HOST_HOOK HookCrouchRowQueued', 'HOST_HOOK HookWpnRowQueued')
# The launcher script holds the "start the attack" and the "fire" command itself (DG loc_657A8).
Swap 'attack start: launcher script counts as aimed' @('loc_5AD97:', 'xor eax, eax', 'loc_5AD99:') @('loc_5AD97:', 'xor eax, eax', 'HOST_HOOK HookWpnAimed', 'loc_5AD99:')
Swap 'attack start: launcher keeps its script' @('loc_5AF07:', 'xor eax, eax', 'mov al, [esi]', 'ITEMLIKE eax') @('loc_5AF07:', 'HOST_HOOK HookWpnLauncherScript', 'jb near loc_5AF9C', 'xor eax, eax', 'mov al, [esi]', 'ITEMLIKE eax')
Swap 'fire command: launcher script fires only a started attack' @('loc_1915B:', 'mov eax, esi', $C, 'call loc_58DE4') @('loc_1915B:', 'HOST_HOOK HookWpnFireGuard', 'jnz near loc_1927A', 'mov eax, esi', $C, 'call loc_58DE4')
# Idle request at the end of the launcher script: it has lowered the weapon itself.
Swap 'idle request: launcher script' @('HOST_HOOK HookCrouchIdle', 'xor eax, eax', 'mov al, [esi+0x1f3]', 'mov ax, [esi+eax*2+0x1e8]', 'cmp ax, 0xf') @('HOST_HOOK HookCrouchIdle', 'xor eax, eax', 'mov al, [esi+0x1f3]', 'mov ax, [esi+eax*2+0x1e8]', 'HOST_HOOK HookWpnLauncherScript', 'jb near loc_1818F', 'cmp ax, 0xf')
# Script commands 437 (mortar sound, DG loc_1EB8A) and 493 (chop sound, DG loc_1F668).
Swap 'script commands' @('xor edi, edi', 'cmp ax, 0x1cf') @('xor edi, edi', 'HOST_HOOK HookWpnCmd', 'jnz near loc_1927A', 'cmp ax, 0x1cf')
# Blade attack starts: the item's own swing sound (DG loc_1E396: trimmer, chain saw).
Swap 'swing sound' @('mov edx, 0x2b11', 'mov eax, 0xb', $C, 'call loc_5CB34', 'ACTION_UNCONDITIONAL_JUMP', 'jmp loc_183AF') `
    @('mov edx, 0x2b11', 'HOST_HOOK HookWpnSwing', 'cmp eax, 0x63', 'jae near loc_183AF', $C, 'call loc_5CB34', 'ACTION_UNCONDITIONAL_JUMP', 'jmp loc_183AF')

# ---- 4. armour and pockets -------------------------------------------------------------------
# Body armour (chest place): points, wear and shown percentage per item (DG loc_48FD0,
# loc_48D08, loc_5D580: leather vest 2 points, never wears, shows 5).
Swap 'armour: points taken off a hit' @('mov al, [ecx+0x3c]', 'sar edx, 0x18', 'ITEMTAB mov, eax, eax, [eax*2+loc_92F1C]') @('mov al, [ecx+0x3c]', 'sar edx, 0x18', 'WXARM eax, WX_ARMOUR')
Swap 'armour: wear' @('mov dl, [ecx+0x3c]', 'ITEMTAB mov, edx, edx, [edx*2+loc_92F12]') @('mov dl, [ecx+0x3c]', 'WXARM edx, WX_ARMOURWEAR')
Swap 'armour: shown percentage' @('mov dl, [ecx+0x3c]', 'ITEMLIKEB dl, ebx', 'xor eax, eax', 'xor esi, esi', 'xor edi, edi', 'sub dl, 0x2d', 'xor ebx, ebx', 'cmp dl, 0x3', $J, 'ja loc_55543', 'and edx, 0xff', 'ACTION_UNCONDITIONAL_JUMP', 'jmp dword near [edx*4+loc_554E0]') `
    @('movzx eax, byte [ecx+0x3c]', 'shl eax, 0x4', 'movzx eax, byte [eax+_guest_wx+WX_ARMOURSHOWN]', 'xor esi, esi', 'xor edi, edi', 'xor ebx, ebx', 'jmp loc_55543')
Swap 'armour: protection of the item itself' @('ITEMCMP eax, 0x31', $J, 'jg loc_38B27', 'ITEMTAB mov, eax, eax, [eax*2+loc_92F1C]') @('ITEMCMP eax, 0x31', $J, 'jg loc_38B27', 'WXARM eax, WX_ARMOUR')
Swap 'armour: enemy judgement 1' @('mov edx, [esi+0x3b]', 'ITEMTAB mov, eax, eax, [eax*2+loc_92F1C]') @('mov edx, [esi+0x3b]', 'WXARM eax, WX_ARMOUR')
Swap 'armour: enemy judgement 2' @('mov edx, [ecx+0x3b]', 'ITEMTAB mov, eax, eax, [eax*2+loc_92F1C]') @('mov edx, [ecx+0x3b]', 'WXARM eax, WX_ARMOUR')
Swap 'armour: enemy judgement 3' @('mov al, dh', 'ITEMTAB mov, edx, eax, [eax*2+loc_92F1C]', 'mov eax, [edi+0x3b]') @('mov al, dh', 'push eax', 'WXARM eax, WX_ARMOUR', 'mov edx, eax', 'pop eax', 'mov eax, [edi+0x3b]')
# Pockets: pocket n is open when the vest gives more than n pockets (guest_item_pockets; DG
# loc_56E40: the Ultra Shield there gives 3).
# Field actors 0..7 and player reserves 48..55 use the same pocket limits.
Swap 'reserve vest pockets' @('cmp ecx, 0x8', $J, 'jge loc_4A4C4', 'sub dl, 0x7') @('cmp ecx, 8', 'jb .player_pockets', 'cmp ecx, 48', 'jb loc_4A4C4', 'cmp ecx, 56', 'jae loc_4A4C4', '.player_pockets:', 'sub dl, 0x7')
Swap 'pockets' @('and edx, 0xff', 'ACTION_UNCONDITIONAL_JUMP', 'jmp dword near [edx*4+loc_4A450]') `
    @('and edx, 0xff', 'movzx ebx, byte [ebx+0x48]', 'movzx ebx, byte [ebx+_guest_item_pockets]', 'cmp ebx, edx', 'ja loc_4A4C4', 'jmp loc_4A4BF')

# ---- 5. saws on vegetation, explosions on vegetation and roofs ---------------------------------
# Noise kinds 10-12 (chopping, whirring, chain saw) need names: the name table moves to the host.
Rename 'the noise name table' 'loc_9655A\b' '_guest_noise_names' 1
# The saw makes its noise when the cut lands (DG loc_1EBD3: script command 438 in the cutting script).
Swap 'saw noise' @('loc_18916:', 'mov dword [loc_229E04], 0xffffffff') @('loc_18916:', 'HOST_HOOK HookWpnSawNoise', 'mov dword [loc_229E04], 0xffffffff')
# A cutting blade may be used on vegetation where nobody stands (DG loc_64021).
Swap 'blade on an empty tile' @('loc_59EA1:', 'xor eax, eax', 'mov al, [esp+0x10]', 'cmp eax, 0x40') @('loc_59EA1:', 'HOST_HOOK HookWpnCutCheck', 'jnz near loc_59EFD', 'xor eax, eax', 'mov al, [esp+0x10]', 'cmp eax, 0x40')
# The blade lands on a tile without a person: cut the plant (DG loc_43DFB, loc_5FC84).
Swap 'blade lands on vegetation' @('loc_35531:', 'xor edx, edx', 'mov eax, [loc_22A054]') @('loc_35531:', 'HOST_HOOK HookWpnCut', 'jnz near loc_35576', 'xor edx, edx', 'mov eax, [loc_22A054]')
# A grenade-size explosion takes 25 points off a plant (DG loc_438BB).
Swap 'explosion on vegetation' @('loc_351A2:', 'mov eax, [loc_92F54]') @('loc_351A2:', 'HOST_HOOK HookWpnVegBlast', 'mov eax, [loc_92F54]')
Swap 'restore vegetation after sector and tree updates' @('jl near loc_2F2B8', 'cmp dword [loc_229FAC], 0x0') @('jl near loc_2F2B8', 'HOST_HOOK HookWpnVegRestore', 'cmp dword [loc_229FAC], 0x0')
Swap 'restore vegetation after tactical quickload' @('mov ecx, 0x100', $C, 'call loc_2A9FC', 'push 0x0') @('mov ecx, 0x100', $C, 'call loc_2A9FC', 'HOST_HOOK HookWpnVegRestore', 'push 0x0')
# A lobbed shell or grenade that comes down on a roof removes the roof piece and says so (DG
# loc_1CCAC); the game itself only played the explosion there.
Swap 'explosion on a roof' @('loc_17525:', 'mov eax, ecx', 'xor edx, edx') @('loc_17525:', 'HOST_HOOK HookWpnRoof', 'mov eax, ecx', 'xor edx, edx')

# ---- 6. per-item rules that went by item number ----------------------------------------------
# Enemy rating of a soldier (loc_6F8DC): what his hand item adds. The first game: gun 3 x item
# number, knife and rock 2, combat knife 5, thrown item (use 149) 15; Deadly Games: the word at +6
# of the weapon record of every item (loc_983C8). guest_wx "threat"; 0xFF = the first game's rule.
Swap 'enemy rating: hand item' @('sub esi, eax', 'xor eax, eax', 'mov al, dl', 'ITEMLIKE eax', 'cmp eax, 0x1') `
    @('sub esi, eax', 'HOST_HOOK HookWpnThreat', $J, 'jz near loc_6F9E7', 'xor eax, eax', 'mov al, dl', 'ITEMLIKE eax', 'cmp eax, 0x1')
# Blade wear on a hit (before loc_35499): the first game halves it for the combat knife (16),
# Deadly Games for the combat knife and the machete (loc_43CA2). guest_wx "halfBladeWear".
Swap 'blade wear: halved' @('mov al, [esi]', 'ITEMCMP eax, 0x10', $J, 'jnz loc_35499') `
    @('mov al, [esi]', 'HOST_HOOK HookWpnBladeWear', $J, 'jz loc_35499')

# ---- test aids (do nothing unless JA_TEST_HAND or JA_WEAPONS_TRACE is set) -------------------
Swap 'trace: play sound' @('loc_5CB34:', 'push esi', 'push edi', 'push ebp') @('loc_5CB34:', 'HOST_HOOK HookWpnTraceSound', 'push esi', 'push edi', 'push ebp')
Swap 'test: script stepper' @('loc_18498:', 'push ebx') @('loc_18498:', 'HOST_HOOK HookWpnTest', 'push ebx')

$head = @"
extern _guest_wx
extern _guest_snd
extern _guest_item_pockets
extern _guest_wpn_scratch
extern _guest_noise_names
extern _HookWpnCameraSound
extern _HookWpnFireGate
extern _HookWpnProj
extern _HookWpnProjB
extern _HookWpnKindEsi
extern _HookWpnKindEdx
extern _HookWpnIsThrow
extern _HookWpnWear
extern _HookWpnLaunched
extern _HookWpnCanAttack
extern _HookWpnSayLoaded
extern _HookWpnCursor
extern _HookWpnPoweredAsStab
extern _HookWpnDrawPoweredCursor
extern _HookWpnRangeCmp
extern _HookWpnLofHeight
extern _HookWpnAimLow
extern _HookWpnSprite
extern _HookWpnFlatRange
extern _HookWpnMortarAp
extern _HookWpnMortarBase
extern _HookWpnMortarDist
extern _HookWpnMortarHalfCl
extern _HookWpnMortarHalfEax
extern _HookWpnMortarCond
extern _HookWpnThrowClamp
extern _HookWpnSteps
extern _HookWpnScatter
extern _HookWpnFrame
extern _HookWpnRow
extern _HookWpnRowQueued
extern _HookWpnLauncherScript
extern _HookWpnAimed
extern _HookWpnFireGuard
extern _HookWpnCmd
extern _HookWpnSwing
extern _HookWpnSawNoise
extern _HookWpnCutCheck
extern _HookWpnCut
extern _HookWpnVegBlast
extern _HookWpnVegRestore
extern _HookWpnRoof
extern _HookWpnTraceSound
extern _HookWpnThreat
extern _HookWpnBladeWear
extern _HookWpnTest
; guest_wx fields
%define WX_FIRE 0
%define WX_FIREVOL 1
%define WX_SHOTNOISE 2
%define WX_HITNOISE 3
%define WX_RELOAD 4
%define WX_FIRES 5
%define WX_MINRANGE 6
%define WX_EXPLOSION 7
%define WX_SWING 8
%define WX_CUTS 9
%define WX_ARMOUR 10
%define WX_ARMOURWEAR 11
%define WX_ARMOURSHOWN 12
; eax = weapon in use. Carry set = the shot makes no noise for listeners.
%macro WPNNOISEGATE 0
push eax
shl eax, 4
cmp byte [eax+_guest_wx+WX_SHOTNOISE], 1
pop eax
%endmacro
; eax = item -> eax = its reload sound
%macro WPNRELOAD 0
shl eax, 4
movzx eax, byte [eax+_guest_wx+WX_RELOAD]
%endmacro
; in loc_584A0 (ebx = soldier, only ebx is on the stack): returns -6 when his launcher or mortar
; is empty (HookWpnCanAttack)
%macro WPNCANATTACK 0
HOST_HOOK HookWpnCanAttack
jz %%ok
pop ebx
ret
%%ok:
%endmacro
; the item's shortest distance for WPNRANGECMP (HookWpnRangeCmp)
%macro WPNMINSAVE 0
push eax
mov eax, edx
shl eax, 4
movzx eax, byte [eax+_guest_wx+WX_MINRANGE]
mov [_guest_wpn_scratch+4], eax
pop eax
%endmacro
; "fires" of the thrown item for HookWpnMortarAp
%macro WPNAPSAVE 0
push eax
movzx eax, byte [edx]
shl eax, 4
movzx eax, byte [eax+_guest_wx+WX_FIRES]
mov [_guest_wpn_scratch+8], eax
pop eax
%endmacro
; WXARM reg32, field: item number -> the armour value as the game's word tables gave it (in the upper half)
%macro WXARM 2
shl %1, 4
movzx %1, byte [%1+_guest_wx+%2]
shl %1, 16
%endmacro

"@
[IO.File]::WriteAllText($Path, $head.Replace("`r`n", "`n") + $source, [Text.Encoding]::ASCII)
