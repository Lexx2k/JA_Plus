# Enemy launchers and mortars need ammunition from the reserve before they can fire. The logic is in
# host-maps.c (HostEnemyLauncherAmmo, and the Hook* functions below, one HOST_HOOK line each; the
# answer comes back in the flags of a "cmp eax, n" for the jump after the hook line).
#   HookLauncherCanAttack    loc_58544  unloaded without ammunition: -6, cannot attack
#   HookLauncherEvaluate     loc_717F8  an unloaded launcher has no throw to evaluate
#   HookLauncherMainThrow    thrown-weapon test of the main hand: a launcher that can fire counts
#   HookLauncherSecondThrow  the same for the second hand
#   HookLauncherDispatch     loc_6D9C3  the AI's dispatch: load the launcher from the reserve
# Two small tests of the "fires" byte of the weapon extras (guest_wx) stay as listing edits.
$ErrorActionPreference = 'Stop'
$assembly = Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'
$source = [IO.File]::ReadAllText($assembly).Replace("`r`n", "`n")
function Replace-Block($before, $after) {
    $before = $before.Replace("`r`n", "`n")
    if ([regex]::Matches($script:source, [regex]::Escape($before)).Count -ne 1) {
        throw "Expected one enemy ammunition hook for $($before.Split("`n")[0])"
    }
    $script:source = $script:source.Replace($before, $after.Replace("`r`n", "`n"))
}

Replace-Block @'
loc_58544:
WPNCANATTACK
'@ @'
loc_58544:
HOST_HOOK HookLauncherCanAttack
jne ai_launcher_can_attack
mov eax, -6
pop ebx
ret
ai_launcher_can_attack:
'@

Replace-Block @'
loc_6EC88:
xor ah, ah
mov [esp], ah
'@ @'
loc_6EC88:
xor ah, ah
mov [esp], ah
HOST_HOOK HookEnemyLauncherCheck
je near loc_6ED62
movzx eax, byte [ebp]
shl eax, 4
cmp byte [eax+_guest_wx+WX_FIRES], 2
je near loc_6ED62
'@

Replace-Block @'
cmp eax, 0x95
ACTION_CONDITIONAL_JUMP_FORWARD
jnz loc_6EDA1
'@ @'
HOST_HOOK HookLauncherMainThrow
je ai_launcher_main_throw
cmp eax, 0x95
ACTION_CONDITIONAL_JUMP_FORWARD
jnz loc_6EDA1
ai_launcher_main_throw:
'@

Replace-Block @'
cmp eax, 0x95
ACTION_CONDITIONAL_JUMP_FORWARD
jnz loc_6EDC9
'@ @'
HOST_HOOK HookLauncherSecondThrow
je ai_launcher_secondary_throw
cmp eax, 0x95
ACTION_CONDITIONAL_JUMP_FORWARD
jnz loc_6EDC9
ai_launcher_secondary_throw:
'@

# Evaluate launchers only through the blast planner, including after a hand swap.
Replace-Block @'
loc_6ECCC:
xor edx, edx
'@ @'
loc_6ECCC:
HOST_HOOK HookEnemyLauncherCheck
je near loc_6ED62
xor edx, edx
'@

# Keep the gun evaluator for a non-enemy's launcher.
Replace-Block @'
lea edx, [esp+0xc]
mov eax, ebp
ACTION_CALL
call loc_717F8
'@ @'
lea edx, [esp+0xc]
mov eax, ebp
HOST_HOOK HookEnemyLauncherCheck
je ai_explosive_plan
movzx eax, byte [ebp]
shl eax, 4
cmp byte [eax+_guest_wx+WX_FIRES], 1
mov eax, ebp
jne ai_explosive_plan
call loc_71590
jmp loc_6EE1C
ai_explosive_plan:
ACTION_CALL
call loc_717F8
'@

# Reuse the blast planner, with the launcher using gun range, aim and AP costs.
Replace-Block @'
movsx ecx, di
mov eax, esi
mov edx, ecx
ACTION_CALL
call loc_56310
mov edx, [esi+0x1a2]
'@ @'
movsx ecx, di
mov eax, esi
mov edx, ecx
HOST_HOOK HookEnemyLauncherRange
jc near loc_71D6D
ACTION_CALL
call loc_56310
mov edx, [esi+0x1a2]
'@

# Reuse the damage loop's three-tile radius and target list for the mortar's blast count.
# The two spare bytes after the friendly-blast flag at esp+0x164 hold the count and mortar flag.
Replace-Block @'
mov [esp+0x15c], bx
'@ @'
mov [esp+0x15c], bx
mov byte [esp+0x165], 0
'@

Replace-Block @'
mov edx, [edx*4+loc_100958]
ACTION_CALL
call loc_72250
'@ @'
mov edx, [edx*4+loc_100958]
HOST_HOOK HookAiMortarBlastTarget
ACTION_CALL
call loc_72250
'@

Replace-Block @'
mov eax, esi
ACTION_CALL
call loc_58B14
xor ecx, ecx
mov [esp+0x168], al
'@ @'
mov eax, esi
HOST_HOOK HookAiMortarBlastCheck
jc near loc_71D6D
setz byte [esp+0x166]
HOST_HOOK HookEnemyLauncherAimCost
jz ai_explosive_cost_ready
ACTION_CALL
call loc_58B14
ai_explosive_cost_ready:
xor ecx, ecx
mov [esp+0x168], al
'@

Replace-Block @'
mov bl, cl
ACTION_CALL
call loc_58BB0
xor ebx, ebx
mov bl, al
'@ @'
mov bl, cl
HOST_HOOK HookEnemyLauncherAimChance
jz ai_explosive_chance_ready
ACTION_CALL
call loc_58BB0
ai_explosive_chance_ready:
xor ebx, ebx
mov bl, al
cmp byte [esp+0x166], 0
jne loc_71C84
'@

Replace-Block @'
loc_717F8:
'@ @'
loc_717F8:
HOST_HOOK HookLauncherEvaluate
jne ai_launcher_evaluate_throw
mov byte [edx], 0
ret
ai_launcher_evaluate_throw:
'@

Replace-Block @'
loc_6D9C3:
mov eax, ecx
'@ @'
loc_6D9C3:
HOST_HOOK HookLauncherDispatch
jne ai_launcher_dispatch
mov word [ecx+0x132], 0xc41
mov byte [ecx+0x1d1], 0
jmp loc_6DAAF
ai_launcher_dispatch:
mov eax, ecx
'@

$hooks = 'HookLauncherCanAttack', 'HookLauncherEvaluate', 'HookEnemyLauncherCheck', 'HookEnemyLauncherRange', 'HookEnemyLauncherAimCost', 'HookEnemyLauncherAimChance', 'HookAiMortarBlastTarget', 'HookAiMortarBlastCheck', 'HookLauncherMainThrow', 'HookLauncherSecondThrow', 'HookLauncherDispatch'
$head = ($hooks | ForEach-Object { "extern _$_" }) -join "`n"
[IO.File]::WriteAllText($assembly, $head + "`n" + $source, [Text.Encoding]::ASCII)
