# Small behaviour changes taken from Deadly Games (see docs\deadly-games-features.md).
#
#  1. Route Alt-S and the menu Save button to the shared tactical save check. It applies the
#     campaign's save mode and can tell the player why a hostile sector prevents saving.
#  2. Mine spotting: a merc about to step on a buried mine notices it when
#         level + explosives/20 - (100 - wisdom)/20   (at least 1)
#     reaches the mine's difficulty. The original compared the experience level alone.
#     Soldier bytes: level +0x192, explosives +0x18F, wisdom +0x18D.
#     (HookFeatureMineSense, host-mods.c)
#  3. Crouched aim: +10 to hit for a shooter who is crouched (animation state 5), as in
#     Deadly Games. The original only made a crouched target harder to hit.
#     (HookCrouchAimBonus, host-mods-crouch.c, which also counts the crouched variants of
#     patch-crouch-fire.ps1 as crouched)
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "Features patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

Swap 'Alt-S in combat' "loc_138C6:`ncmp byte [loc_92DCB], 0x0`n" "loc_138C6:`njmp loc_138DC`ncmp byte [loc_92DCB], 0x0`n"
Swap 'menu quick save in combat' "cmp byte [loc_22A1F9], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_4B7E3`n" "cmp byte [loc_22A1F9], 0x0`n"
Swap 'mine spotting level' "mov ebx, [esi+0x18f]`nsar eax, 0x18`nsar ebx, 0x18`ncdq `n" "sar eax, 0x18`nHOST_HOOK HookFeatureMineSense`ncdq `n" 2
Swap 'mine sweep' "loc_1A6F0:`nxor eax, eax" "loc_1A6F0:`nHOST_HOOK HookFeatureMineSweep`njc near loc_1A96D`njz near loc_1A7A1`nxor eax, eax"
Swap 'protect crates from native flags' "loc_19D74:`npush ebx" "feature_skip_mine_flag:`nret`nloc_19D74:`nHOST_HOOK HookFeatureMineFlag`njc feature_skip_mine_flag`npush ebx"
Swap 'skip crate items on movement' "movzx edi, byte [esi+0x17a]`ncmp edi, 0x28" "HOST_HOOK HookFeatureContainerStep`njc near loc_1BC3C`nmovzx edi, byte [esi+0x17a]`ncmp edi, 0x28"
Swap 'detect crate marker during opening' "loc_3BA33:`ntest al, al" "loc_3BA33:`nHOST_HOOK HookFeatureCrateTrap`ntest al, al"
Swap 'authored patrol' "loc_6DBBD:`nmov eax, [ebx+0x187]" "loc_6DBBD:`nHOST_HOOK HookMapPatrol`njc near loc_6DE30`nmov eax, [ebx+0x187]"
Swap 'guard radius' "loc_6FB2A:`nmov [esp+0xc], al" "loc_6FB2A:`nHOST_HOOK HookMapGuardRadius`nmov [esp+0xc], al"
Swap 'trap interaction' "loc_3B9D8:`npush esi" "map_trap_done:`nret 0x4`nloc_3B9D8:`nHOST_HOOK HookMapTrapInteraction`njc map_trap_done`npush esi"
Swap 'step trigger' "loc_1BBE0:`nand ebx, 0xff" "loc_1BBE0:`nHOST_HOOK HookMapTrapStep`nand ebx, 0xff"
Swap 'trap reset' "loc_37A0C:`npush" "loc_37A0C:`nHOST_HOOK HookMapTrapReset`npush"
Swap 'crouched aim bonus' "loc_56675:`ncmp byte [esp+0x4], 0x0`n" "loc_56675:`nHOST_HOOK HookCrouchAimBonus`ncmp byte [esp+0x4], 0x0`n"

$head = "extern _HookFeatureMineSense`nextern _HookFeatureMineSweep`nextern _HookFeatureMineFlag`nextern _HookFeatureContainerStep`nextern _HookFeatureCrateTrap`nextern _HookMapPatrol`nextern _HookMapGuardRadius`nextern _HookMapTrapInteraction`nextern _HookMapTrapStep`nextern _HookMapTrapReset`nextern _HookCrouchAimBonus`n`n"
[IO.File]::WriteAllText($Path, $head + $source, [Text.Encoding]::ASCII)
