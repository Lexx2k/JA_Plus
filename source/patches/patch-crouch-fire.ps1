# Shoot while crouched, ported from Deadly Games (see docs\deadly-games-features.md).
#
# In the original a crouched merc (animation state 5) who aims is switched to the standing
# raise/aim/fire/lower states 26-29 (pistol) or 30-33 (rifle, shotgun) and ends up standing.
# Deadly Games has separate crouched states 38-45 for this, with their own pictures.
#
# Here the state numbers stay 26-33, because the engine classifies soldiers by state number
# ranges in many places (4..56 is "up and able", 57 and above is dying or dead, tables of 68
# entries, a jump table of 64) and an appended state number would be misread by all of them.
# Instead each of the eight states has a crouched variant of its animation script:
#
#   - the script table (68 rows of 80 bytes at loc_106C18, read from JAGGED.DAT) moves to the
#     76-row array guest_anim_scripts in host-mods-crouch.c; rows 68-75 are the Deadly Games scripts
#     of states 38-45, loaded by the host from data\crouch-fire.bin
#   - when a soldier enters one of the states 26-33 and his current script is the crouched
#     idle (row 5) or already a crouched variant, the script pointer is set to row state+42
#     (HookCrouchRow, HookCrouchRowQueued). "Is crouched" is therefore: state 5, or script pointer
#     inside rows 68-75. Only done when the data file was loaded (guest_crouch_fire); without it
#     nothing changes.
#   - the variants use frame numbers 182-195, which the first game's SH.DAT (182 frames per
#     direction) does not have. The frame/command limit 182 becomes 196 in the script stepper
#     and in the soldier drawing routine, and the drawing routine takes those frames from the
#     pointer table guest_crouch_frames (8 directions x 14) filled by the host (HookCrouchFrame).
#   - "back to idle" (request for state 4) from a crouched variant goes to state 5 after the
#     crouched lowering script, as Deadly Games does with "4 + crouched"; a request to walk
#     (state 21) lowers the gun, stands up (state 7) and then walks (HookCrouchIdle, HookCrouchWalk)
#   - the crouch toggle, the "target is crouched" penalty and the stray-bullet test that spares
#     low soldiers also count a crouched variant as crouched (HookCrouchCmpEsi, and the macro
#     CROUCHSTATE, which patch-quirks.ps1 uses too); so does the crouched shooter's +10 of
#     patch-features.ps1, whose hook HookCrouchAimBonus is in host-mods-crouch.c
#
# Every place is one HOST_HOOK line (source\host\host-hook.h); the logic is in the Hook* functions
# of host-mods-crouch.c. Apply after patch-recipes.ps1, patch-roster.ps1 and patch-features.ps1.
# Every snippet must match exactly once.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('_guest_anim_scripts')) { throw 'Crouch patch: already applied.' }
if (-not $source.Contains('HOST_HOOK HookCrouchAimBonus')) { throw 'Crouch patch: apply patch-features.ps1 first.' }

function Swap([string]$what, [string]$needle, [string]$replacement) {
    $first = $script:source.IndexOf($needle, [StringComparison]::Ordinal)
    if ($first -lt 0 -or $script:source.IndexOf($needle, $first + 1, [StringComparison]::Ordinal) -ge 0) {
        throw "Crouch patch: '$what' must match exactly once."
    }
    $script:source = $script:source.Remove($first, $needle.Length).Insert($first, $replacement)
}

# Frames 182-195 are pictures, not script commands (the first command number is 436).
Swap 'script stepper: frame limit' "cmp eax, 0xb6`n" "cmp eax, 0xc4`n"
Swap 'soldier drawing: frame limit' "cmp edi, 0xb6`n" "cmp edi, 0xc4`n"
Swap 'soldier drawing: frame address' "mov eax, [ebx+eax*4+loc_A5588]`nmov ebx, [eax*4+loc_123B08]`n" "HOST_HOOK HookCrouchFrame`n"

# Script row of a state: crouched variant where it applies.
Swap 'script row when a state starts' "loc_18441:`nadd edx, eax`n" "loc_18441:`nadd edx, eax`nHOST_HOOK HookCrouchRow`n"
Swap 'script row for a jump inside a script' "mov edx, loc_106C18`nshl eax, 0x4`nadd edx, eax`nmov eax, [esi+0x90]`n" "mov edx, loc_106C18`nshl eax, 0x4`nadd edx, eax`nHOST_HOOK HookCrouchRow`nmov eax, [esi+0x90]`n"
Swap 'script row of a queued state' "mov esi, loc_106C18`nshl eax, 0x4`nadd esi, eax`n" "mov esi, loc_106C18`nshl eax, 0x4`nadd esi, eax`nHOST_HOOK HookCrouchRowQueued`n"

# State request routine loc_17F90: idle and walk requests from a crouched variant.
Swap 'idle request' "loc_1804F:`n" "loc_1804F:`nHOST_HOOK HookCrouchIdle`n"
Swap 'walk request, pistol' "loc_18105:`nmov bl, 0x1`nmov ecx, 0x1d`nmov [esp+0x8], bl`n" "loc_18105:`nmov bl, 0x1`nmov ecx, 0x1d`nmov [esp+0x8], bl`nHOST_HOOK HookCrouchWalk`n"
Swap 'walk request, rifle' "loc_18115:`nmov bl, 0x1`nmov ecx, 0x21`nmov [esp+0x8], bl`n" "loc_18115:`nmov bl, 0x1`nmov ecx, 0x21`nmov [esp+0x8], bl`nHOST_HOOK HookCrouchWalk`n"

# Places that ask "is this soldier crouched" (ZF from the hook to the jnz after it).
Swap 'crouch toggle 1' "cmp eax, 0x5`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_1DD4A`n" "HOST_HOOK HookCrouchCmpEsi`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_1DD4A`n"
Swap 'crouch toggle 2' "cmp eax, 0x5`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_1E369`n" "HOST_HOOK HookCrouchCmpEsi`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_1E369`n"
Swap 'to-hit: crouched target' "mov al, [ebx+eax*2+0x1e8]`nmov [esp+0x8], al`n" "mov al, [ebx+eax*2+0x1e8]`nCROUCHSTATE ebx`nmov [esp+0x8], al`n"
Swap 'stray bullet: low soldier' "and eax, 0xffff`nmov eax, [eax+loc_9300A]`n" "and eax, 0xffff`nCROUCHSTATE esi`nmov eax, [eax+loc_9300A]`n"

# The script table itself.
$moved = ([regex]::Matches($source, 'loc_106C18\b')).Count
if ($moved -ne 9) { throw "Crouch patch: expected 9 references to the script table loc_106C18, found $moved." }
$source = [regex]::Replace($source, 'loc_106C18\b', '_guest_anim_scripts')

$hooks = 'HookCrouchFrame', 'HookCrouchRow', 'HookCrouchRowQueued', 'HookCrouchIdle', 'HookCrouchWalk', 'HookCrouchCmpEsi',
    'HookCrouchStateEbx', 'HookCrouchStateEsi'
$head = "extern _guest_anim_scripts`n" + (($hooks | ForEach-Object { "extern _$_" }) -join "`n") + "`n" + @"
; CROUCHSTATE soldier (ebx or esi): al = state of the soldier; becomes 5 for a crouched variant
%macro CROUCHSTATE 1
%ifidni %1, ebx
HOST_HOOK HookCrouchStateEbx
%elifidni %1, esi
HOST_HOOK HookCrouchStateEsi
%else
%error CROUCHSTATE: soldier register must be ebx or esi
%endif
%endmacro

"@
[IO.File]::WriteAllText($Path, $head.Replace("`r`n", "`n") + $source, [Text.Encoding]::ASCII)
