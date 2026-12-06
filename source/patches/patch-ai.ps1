# Enemy AI rules taken from Deadly Games (see docs\deadly-games-enemy-ai.md). Once patch-ai.ps1
# (first batch: D3, D4, D6, D10, D11, D12, D14) and patch-ai2.ps1 (second step: the attack-versus-
# cover decision D1, the new cover evaluation D2, the mortar condition on D6); host part:
# host-mods-ai.c, the Hook* functions of the AI section, where each rule is described at its hook.
# Every site tests the byte guest_ai_enhanced, which is always 1 since 2026-11-30 (the former
# "enhancedAi" setting is ignored); with the byte at 0
# each site runs the original instructions unchanged.
#
# Every site is one HOST_HOOK line (source\host\host-hook.h). A decision comes back in the flags:
# ZF = 1 takes the first jump after the hook line, CF = 1 the second; with neither the original
# instructions after them run. What stays in the listing: the hook lines and their jumps, the
# switch tests before jumps to existing labels (D3), the D12 weight table redirect (the table is
# guest_ai_weights in host-mods-ai.c), two one-line stores of the turn flag (guest_ai2_turned),
# the label ai_d11_exit. The timer checkpoints the former assembly had in its loops are
# host_guest_checkpoint calls in the C code (source\host\host-hook.h).
#
# Soldier fields used (JA1 offset = Deadly Games offset):
#   +0x000 item in hand, +0x002 its condition (12-byte slot: item, units, condition)
#   +0x0BB alert = 0x1B7        +0x13A opponent list = 0x9C     +0x17A slot id = 0x176
#   +0x183 life = 0x1AB         +0x184 full life = 0x1BE        +0x18D wisdom = 0x1C7
#   +0x1A5 action points = 0x1D8   +0x1B2 = 0x18B (radio is refused from 0x9A up)
#   +0x1C0 = 0x195 (noise knowledge)   +0x1D3 attitude = 0x19C  +0x1D5 opponents in sight = 0x1F0
# Globals: public knowledge loc_10D860, soldier pointers loc_100958, random loc_53538.
#
#  D10  loc_71590 best shot: a target with a lower hit chance may replace the current best
#       when its attack value is positive and not lower; not if its chance is under half the
#       best while that target has 15 life or more.  (DG loc_9AB4E..loc_9AB90)
#  D11  loc_717F8 best throw: with fewer than 2 opponents in sight nothing is thrown unless
#       own life is at most half of full life.  (DG loc_9AE8B..loc_9AEC9)
#  D3   loc_6EB54 Black: leaving water or gas comes before the attack evaluation; at morale 0
#       cover is tried first and the man runs only if none was found.  (DG loc_977E9, loc_97D73)
#  D4   loc_6EB54 Black: a gun in hand below condition 10 is not considered for a shot.
#  D6   loc_6EB54 Black: before turning to face, radio with chance 25 x (opponents I see that
#       the team does not).  DG allows this only while a mortar man waits for a spotter
#       (loc_2D3F08): with a mortar in the game (guest_ai_mortar_item), only while a team mate
#       who holds it has no opponent in sight.  (DG loc_97DB5)
#  D12  loc_6F314 morale: knowledge weights 40/60/80/25/100/90/75/60 for knowledge -3..4
#       (JA1 60/70/80/50/100/90/80/70); attitude 1 never falls to 0, attitude 2 is always 1.
#  D14  loc_70850 cover search radius: JA1's 3/5/7 by difficulty (the same values as DG's
#       levels 1 to 3), then attitude 0: +1, 1/2: -2, 3/4: +2, 5: -1; at most wisdom/10; no
#       search at 0 or less; at most AP/2 when alert >= 2 (JA1: only when alert = 3).
#  D1/D2  Black, Yellow and Red: the transplanted Deadly Games routines (now C):
#   loc_99570 -> ai2_badtile     tile is deep water, or gas for a computer-run man without mask
#   loc_995E4 -> ai2_percent     "% better" of the best tile over the current one
#   loc_99638 -> ai2_sidestep    opponent's best line of fire after a step to an adjacent tile
#   loc_997A4 -> ai2_coverval    value of one tile against one opponent
#   loc_99B7C -> ai2_cover       find the best cover tile; result tile, % better in guest_ai2_percent
#   loc_97B93..loc_97D4B -> ai2_decide   Black: offense (hit chance) against defense (% better)
#   loc_97D73 -> HookAiBlack     Black: run when hopeless or unable to attack and no cover found
#   loc_4E690 (pure rule, inlined in ai2_sidestep), loc_2EBD8 mode 0 -> ai2_passable
#
# Mapping, Deadly Games -> this game (all read on both sides unless marked):
#   soldier: tile/x/y 0x14C/0x14E/0x150 -> 0x114/0x116/0x118; slot 0x176 -> 0x17A;
#     active/in sector/life 0x1A9/0x1AA/0x1AB -> 0x182/0x138/0x183; alert 0x1B7 -> 0xBB;
#     action points 0x1D8 -> 0x1A5; wisdom 0x1C7 -> 0x18D; attitude 0x19C -> 0x1D3;
#     orders 0x19D -> 0x1D4 (DG 0,2,3,5,6 = ours 0,1,2,3,4); opponents in sight 0x1F0 -> 0x1D5;
#     opponent list 0x9C -> 0x13A; action data 0x166 -> 0x132; home tile 0x164 -> 0x12E;
#     gas mask slot 0x27 item 0x4C -> 0x24 item 0x28
#   map tile record (12 bytes at loc_2FBB58 -> 8 bytes at loc_100A18): terrain +0, object +1,
#     +3, gas bit 0x80 of +5 at the same offsets
#   routines: loc_6109C(man,tile,1,0,1,9999,3,0) -> loc_580CC(man,tile,1) line of fire in %;
#     loc_983C8 -> loc_6F8DC threat value (ours keeps its own terms: D13 is not ported);
#     loc_5E420 -> loc_56210 full action points; loc_284C0 -> loc_1FD28 range;
#     loc_1A8B0 -> loc_15A24 tile distance; loc_1ADD8/loc_1ADF4 -> loc_15E50/loc_15E6C;
#     loc_51858/loc_5183C -> loc_47010/loc_46FF4 step in a direction; loc_2F470 -> loc_23A10
#     water test; loc_94E00(man,tile,2,1) -> loc_72578 + loc_1D32C (as our own cover finder
#     calls them; ours refuses water tiles, DG's call allows them); loc_98044 -> loc_6F314
#   globals: soldier pointers loc_100958; public knowledge loc_30C670 -> loc_10D860; personal
#     last-seen tiles loc_30CD78 -> loc_10E190 / loc_10DA90; knowledge table loc_105F83 ->
#     loc_95DE7; weights loc_11978C -> guest_ai_weights; difficulty radius -> loc_95C60;
#     opponent work table loc_4C4980 -> guest_ai2_opp; loc_11977C -> guest_ai2_turned;
#     soldier byte 0x189 ("my last attack did damage") -> guest_ai2_hit[slot]
#     (neither flag exists in this game; both are kept by the host and written at the places
#     that correspond to DG's: loc_4A3FD -> end of loc_392FC, loc_95EFC -> loc_6D904,
#     loc_95F2B -> loc_6D924, loc_94CC4 -> the inline copy in loc_6D1A8, loc_95BAC -> loc_10696;
#     these places were matched by what they do, the routines around them were not read through)
#   opponents: DG compares the side byte 0x1FB; ours takes them by slot range as loc_70850 does,
#     and the publicly known position is the opponent's word 0x108 as in loc_70850.
#   left out: network packets (loc_94BE0, loc_11034), crouching (D5), the path budget
#     loc_109D20 (replaced by "cost > action points" when alert >= 2), DG-only soldier bytes
#     0x185 / 0x1FC (0x1FC = 0 is read as "slot 8 and up").
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookAiBlack')) { throw 'AI patch: already applied.' }

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $needle = $needle.Replace("`r`n", "`n"); $replacement = $replacement.Replace("`r`n", "`n")
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "AI patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

# ---- D10: shot target rule (ZF: the new best, CF: not) ------------------------------------
Swap 'D10 shot target' "mov ch, [eax+0x3]`ncmp cl, ch`nACTION_CONDITIONAL_JUMP_FORWARD`njbe loc_717C7`n" `
    "mov ch, [eax+0x3]`nHOST_HOOK HookAiShotTarget`njz loc_7179D`njc loc_717C7`ncmp cl, ch`nACTION_CONDITIONAL_JUMP_FORWARD`njbe loc_717C7`n"

# ---- D11: grenade discipline (ZF: nothing is thrown) ----------------------------------------
Swap 'D11 throw count' "jl near loc_71907`nxor edx, edx`nmov [esp+0x150], edx`n" `
    "jl near loc_71907`nHOST_HOOK HookAiThrowCount`njz ai_d11_exit`nxor edx, edx`nmov [esp+0x150], edx`n"
Swap 'D11 exit label' "add esp, 0x1a4`n" "ai_d11_exit:`nadd esp, 0x1a4`n"

# ---- D3: Black ordering ----------------------------------------------------------------------
Swap 'D3 escape first' "loc_6EC40:`n" "loc_6EC40:`nHOST_HOOK HookAiEscape`njz loc_6F28F`n"
Swap 'D3 morale 0: cover first' "mov bh, [esp+0x40]`ntest bh, bh`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_6F0D5`n" `
    "mov bh, [esp+0x40]`ntest bh, bh`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_6F0D5`ncmp byte [_guest_ai_enhanced], 0x0`njnz loc_6F0D5`n"
Swap 'D3 morale 0: run when no cover' "loc_6F134:`n" "loc_6F134:`nHOST_HOOK HookAiNoCover`njz loc_6F28F`n"
# The water/gas escape already ran (D3) and the radio check (D6) sits at loc_6F1F7.
Swap 'D3 late escape skipped' "loc_6F170:`n" "loc_6F170:`ncmp byte [_guest_ai_enhanced], 0x0`njnz loc_6F1F7`n"

# ---- D4: worn-out gun ------------------------------------------------------------------------
Swap 'D4 gun condition' "cmp eax, 0x92`nACTION_CONDITIONAL_JUMP_FORWARD`njnz near loc_6F284`n" `
    "cmp eax, 0x92`nACTION_CONDITIONAL_JUMP_FORWARD`njnz near loc_6F284`nHOST_HOOK HookAiWornGun`njz loc_6ED62`n"
Swap 'check for a shot before reading target life' "call loc_71590`nxor eax, eax`nmov al, [esp+0x1]`nshl eax, 0x9`nmovsx eax, byte [eax+loc_FAADB]`n" `
    "call loc_71590`ncmp byte [esp], 0`nje loc_6ED62`nxor eax, eax`nmov al, [esp+0x1]`nshl eax, 0x9`nmovsx eax, byte [eax+loc_FAADB]`n"

# ---- D1: the Black decision (ZF: action in eax, CF: on to loc_6F1F7) -------------------------
Swap 'Black decision' "loc_6F015:`n" "loc_6F015:`nHOST_HOOK HookAiBlack`njz loc_6F28F`njc loc_6F1F7`n"

# ---- D6: radio from Black --------------------------------------------------------------------
Swap 'D6 radio' "loc_6F1F7:`n" "loc_6F1F7:`nHOST_HOOK HookAiRadio`njz loc_6F28F`n"

# ---- D12: morale -----------------------------------------------------------------------------
Swap 'D12 knowledge weights' "mov esi, loc_6D1A0`n" `
    "mov esi, loc_6D1A0`ncmp byte [_guest_ai_enhanced], 0x0`njz ai_d12_weights_chosen`nmov esi, _guest_ai_weights`nai_d12_weights_chosen:`n"
Swap 'D12 attitude floors' "loc_6F729:`n" "loc_6F729:`nHOST_HOOK HookAiMoraleFloor`n"

# ---- D14: cover search radius (ZF: radius in ebx, CF: no search) -----------------------------
Swap 'D14 cover radius' "mov bl, [ebx*2+loc_95C60]`ncmp eax, 0x3`n" `
    "mov bl, [ebx*2+loc_95C60]`nHOST_HOOK HookAiCoverRadius`njz loc_70B10`njc loc_70FC2`ncmp eax, 0x3`n"

# ---- D2: Yellow and Red use the same cover finder (ZF: done in C, tile in eax) ---------------
Swap 'Yellow cover' "mov eax, esi`nxor edx, edx`nACTION_CALL`ncall loc_70850`n" `
    "HOST_HOOK HookAiYellow`njz ai2_yellow_done`nmov eax, esi`nxor edx, edx`nACTION_CALL`ncall loc_70850`nai2_yellow_done:`n"
Swap 'Red cover' "xor edx, edx`nmov dl, al`nmov eax, esi`nACTION_CALL`ncall loc_70850`n" `
    "HOST_HOOK HookAiRed`njz ai2_red_done`njc loc_6EA46`nxor edx, edx`nmov dl, al`nmov eax, esi`nACTION_CALL`ncall loc_70850`nai2_red_done:`n"

# ---- "my last attack did damage" and "the last action was a turn" ----------------------------
Swap 'damage dealt' "mov cl, [esp+0x8]`nmov [esi+0x1da], dl`n" "mov cl, [esp+0x8]`nHOST_HOOK HookAiHit`nmov [esi+0x1da], dl`n"
Swap 'turn begins' "loc_10696:`nmov eax, ebx`nACTION_CALL`ncall loc_6D574`nmov eax, [ebx+0xb8]`nsar eax, 0x18`n" `
    "loc_10696:`nHOST_HOOK HookAiTurnBegins`nmov eax, ebx`nACTION_CALL`ncall loc_6D574`nmov eax, [ebx+0xb8]`nsar eax, 0x18`nHOST_HOOK HookAiTurnAlert`n"
Swap 'execute entry' "loc_6D904:`npush ebx`npush ecx`npush edx`nmov ecx, eax`n" `
    "loc_6D904:`npush ebx`npush ecx`npush edx`nmov ecx, eax`nHOST_HOOK HookAiExecute`nHOST_HOOK HookAiCrouchExecute`njc near ai_execute_return`n"
Swap 'execute return' "loc_6DAAF:`nxor al, al`npop edx`n" "loc_6DAAF:`nxor al, al`nai_execute_return:`npop edx`n"
Swap 'crouch completion' "loc_6D427:`nxor eax, eax`n" `
    "loc_6D427:`nHOST_HOOK HookAiCrouchComplete`njc near loc_6D503`nxor eax, eax`n"
Swap 'crouch cost' "dd loc_6D892`ndd loc_6D8B2`ndd loc_6D892`n" `
    "dd loc_6D892`ndd loc_6D8AB`ndd loc_6D892`n"
Swap 'crouch after yellow search' "loc_6E366:`nxor eax, eax`nloc_6E368:" `
    "loc_6E366:`nxor eax, eax`nHOST_HOOK HookAiCrouchIdle`nloc_6E368:"
Swap 'crouch when tired in red' "loc_6EB0C:`ncmp byte [esp+0x4], 0x0" `
    "loc_6EB0C:`nHOST_HOOK HookAiCrouchTired`njc near loc_6EB35`ncmp byte [esp+0x4], 0x0"
# DG loc_95F2B (action 1, turn to face): the flag is set.
Swap 'execute turn' "loc_6D924:`n" "loc_6D924:`nmov byte [_guest_ai2_turned], 0x1`n"
# DG loc_94CC4 (drop the current action when the situation changed): the flag is cleared.
Swap 'action dropped' "jz loc_6D3B7`nmov byte [ebx+0x1c1], 0x0`n" "jz loc_6D3B7`nmov byte [_guest_ai2_turned], 0x0`nmov byte [ebx+0x1c1], 0x0`n"

$head = @'
extern _guest_ai_enhanced
extern _guest_ai_weights
extern _guest_ai2_turned
extern _HookAiShotTarget
extern _HookAiThrowCount
extern _HookAiEscape
extern _HookAiNoCover
extern _HookAiCrouchIdle
extern _HookAiCrouchTired
extern _HookAiCrouchExecute
extern _HookAiCrouchComplete
extern _HookAiWornGun
extern _HookAiBlack
extern _HookAiRadio
extern _HookAiMoraleFloor
extern _HookAiCoverRadius
extern _HookAiYellow
extern _HookAiRed
extern _HookAiHit
extern _HookAiTurnBegins
extern _HookAiTurnAlert
extern _HookAiExecute

'@
[IO.File]::WriteAllText($Path, $head.Replace("`r`n", "`n") + $source, [Text.Encoding]::ASCII)
