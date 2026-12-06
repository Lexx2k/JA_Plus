# Mortar spotters: a mortar crew whose spotter (slot 40 and up) has no personal sight of the enemy
# acts on the team's current reports (the byte list loc_10D860), as Deadly Games' indirect-fire
# planner does. Needs the enhanced AI (guest_ai_enhanced). The logic is in host-maps.c:
#   HookMortarSpotter     loc_6D7E0 (the AI's state test): a spotter without sight of his own checks
#                         the reports before the movement is chosen; ZF = 1 returns action 12.
#   HookMortarTargetSeen  the indirect-fire planner's target test accepts personal sight or a
#                         current team report; ZF = 1: the target counts.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
function Replace-Block($before, $after) {
    $before = $before.Replace("`r`n", "`n")
    if ([regex]::Matches($script:source, [regex]::Escape($before)).Count -ne 1) {
        throw "Expected one mortar spotter hook at $($before.Split("`n")[0])"
    }
    $script:source = $script:source.Replace($before, $after.Replace("`r`n", "`n"))
}

# Check a spotter's contacts before selecting movement when the crew has no personal sight.
Replace-Block @'
loc_6D7E0:
mov bl, [eax+0xbb]
'@ @'
loc_6D7E0:
HOST_HOOK HookMortarSpotter
jz near loc_6D816
mov bl, [eax+0xbb]
'@

# DG's indirect-fire planner accepts personal sight or a current team report.
Replace-Block @'
mov eax, [esp+0x14c]
movsx eax, byte [eax]
cmp eax, 0x1
ACTION_CONDITIONAL_JUMP_FORWARD
jnz loc_7197B
movzx ebp, byte [esp+0x17c]
'@ @'
mov eax, [esp+0x14c]
HOST_HOOK HookMortarTargetSeen
jnz near loc_7197B
movzx ebp, byte [esp+0x17c]
'@

[IO.File]::WriteAllText($Path, "extern _HookMortarSpotter`nextern _HookMortarTargetSeen`n" + $source, [Text.Encoding]::ASCII)
