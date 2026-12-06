# Auto-bandage after a sector is cleared. Host side: host-mods-autobandage.c (description there).
#
# Once three scripts: patch-autobandage-popup.ps1 (the "Auto-bandage squad?" prompt on the tactical
# exit confirmation's panel and native Yes/No buttons, loc_278A0), patch-autobandage-actions.ps1
# (the action bridges to the original path, movement, inventory and treatment routines, which C
# called directly) and this one (entry and tactical lifecycle). The prompt and the bridges are now
# C (host_guest_call); the listing keeps the hook lines, the input cut-off, the 3x timers and the
# private return of the path probe. Applied before patch-swap-mercs.ps1, which jumps to
# autobandage_route_result from the pathfinder.
#
#  1. after loc_3A0B0 (enemy death, count reached zero)  -> HookAbSectorClear
#  2. loc_10A7D, every tactical frame                     -> HookAbFrame (prompt, the medics' jobs)
#  3. loc_107BC tactical entry                            -> HookAbReset
#  4. loc_11358, loc_2C8CF leaving / confirmed load       -> HookAbLeave (stop the medics, reset)
#  5. loc_13490 tactical input while aid runs             -> autobandage_input: HookAbInput, eax = 0
#  6. the round countdown (loc_5F065) and the animation timer run at 3x while aid runs
#  7. loc_40810 with ebx = 0x6163 returns the route's first step (autobandage_route_result)
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookAbFrame')) { throw 'Auto-bandage: already applied.' }
foreach ($label in @('loc_278A0', 'loc_72578', 'loc_1C608', 'loc_1EE84', 'loc_197D8', 'loc_58760',
                     'loc_4A464', 'loc_151BC', 'loc_3D750', 'loc_3D98C', 'loc_15260')) {
    if (!$source.Contains($label + ':')) { throw "Auto-bandage: missing $label." }
}

function Swap([string]$before, [string]$after) {
    if ([regex]::Matches($script:source, [regex]::Escape($before)).Count -ne 1) {
        throw "Auto-bandage lifecycle expected one match for $before"
    }
    $script:source = $script:source.Replace($before, $after)
}

# The enemy death routine invokes the sector victory routine only when the count reaches zero.
# Returning to real time after quiet turns or loss of contact never passes through this site.
Swap "call loc_3A0B0`nACTION_UNCONDITIONAL_JUMP`njmp loc_3A7EB" `
     "call loc_3A0B0`nHOST_HOOK HookAbSectorClear`nACTION_UNCONDITIONAL_JUMP`njmp loc_3A7EB"

# Run after the native turn-mode update and before accepting new tactical commands.
Swap "loc_10A7D:`ncmp dword [loc_92E38], 0x0" `
     "loc_10A7D:`nHOST_HOOK HookAbFrame`ncmp dword [loc_92E38], 0x0"

# Cancel before leaving the tactical map or replacing soldier records from a confirmed load.
Swap "loc_107BC:`ncall pov_tactical" "loc_107BC:`nHOST_HOOK HookAbReset`ncall pov_tactical"
Swap "loc_11358:`npush 0x0" "loc_11358:`nHOST_HOOK HookAbLeave`npush 0x0"
Swap "loc_2C8CF:`nmov byte [loc_92DE1], 0x1" `
     "loc_2C8CF:`nHOST_HOOK HookAbLeave`nmov byte [loc_92DE1], 0x1"

# The scheduler owns the medics' orders and equipment changes while it is active.
# Consume tactical input during that time, including save shortcuts. Escape cancels.
Swap "loc_13490:`nHOST_HOOK HookGroupCheck" `
     "loc_13490:`ncmp byte [_guest_ab_active], 0`njnz near autobandage_input`nHOST_HOOK HookGroupCheck"

# C advances tactical rounds by increasing loc_92F60. Apply the same
# countdown mechanism during aid, at 3x so walking remains usable. C's
# command itself stops the squad's current orders before changing the rate.
Swap "loc_5F065:`ncmp dword [loc_229D1C], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njle loc_5F089`nmov eax, [loc_92F60]`nsub [loc_229D1C], eax" `
     "loc_5F065:`ncmp dword [loc_229D1C], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njle loc_5F089`nmov eax, [loc_92F60]`ncmp byte [_guest_ab_active], 0`nje autobandage_round_timer`nlea eax, [eax+eax*2]`nautobandage_round_timer:`nsub [loc_229D1C], eax"

# Keep the animation timer at the same multiplier as the tactical round.
Swap "mov ecx, [loc_92F60]`nsub [eax+0xb0], ecx`nmov ecx, [loc_92F60]" `
     "mov ecx, [loc_92F60]`ncmp esi, 8`njae autobandage_animation`ncmp byte [_guest_ab_active], 0`nje autobandage_animation`nlea ecx, [ecx+ecx*2]`nautobandage_animation:`nsub [eax+0xb0], ecx`nmov ecx, [loc_92F60]"

$externs = @"
extern _guest_ab_active
extern _HookAbSectorClear
extern _HookAbFrame
extern _HookAbReset
extern _HookAbLeave
extern _HookAbInput

"@

$code = @'

; loc_13490 while the medics work: the key is read and dropped (Escape cancels); no command.
autobandage_input:
HOST_HOOK HookAbInput
xor eax, eax
ret

; Private path probe result (loc_40810 with ebx = 0x6163, patch-swap-mercs.ps1 jumps here from
; loc_4102B): the route's first step instead of the native boolean.
autobandage_route_result:
movzx eax, cx
add esp, 0x48
pop ebp
pop edi
pop esi
pop ecx
ret
'@

$source = $externs.Replace("`r`n", "`n") + "`n" + $source.TrimEnd("`n") + "`n" + $code.Replace("`r`n", "`n") + "`n"
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
