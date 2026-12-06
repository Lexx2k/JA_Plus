# DG ends a regular team turn at loc_14BFE. Interrupt handoffs (loc_1616A
# and loc_168E8) have their own presentation and do not play the turn cue.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
function Swap([string]$before, [string]$after) {
    if ([regex]::Matches($script:source, [regex]::Escape($before)).Count -ne 1) {
        throw "Turn sound: expected one match for $before"
    }
    $script:source = $script:source.Replace($before, $after)
}

# The native AI sweep visits guard and opponent slots in sequence. Announce the
# first ordinary banner for each team. Rejected slots never reach these labels.
# 0 = outside a sweep, 1 = awaiting its first team, 2 = guards, 3 = opponents.
Swap "loc_12404:`npush ebx" "loc_12404:`nmov byte [_guest_turn_sound_owner], 1`npush ebx"
foreach ($banner in @(
    @{ label = 'loc_10640'; text = 'loc_9AB47'; team = 2 }
    @{ label = 'loc_10627'; text = 'loc_9AB2D'; team = 3 }
)) {
    $label = $banner.label
    $team = $banner.team
    $original = "mov esi, " + $banner.text
    Swap "${label}:`n$original" @"
${label}:
pushfd
cmp byte [_guest_turn_sound_owner], 0
je turn_sound_done_$team
cmp byte [_guest_turn_sound_owner], $team
je turn_sound_done_$team
mov byte [_guest_turn_sound_owner], $team
HOST_HOOK HookTurnSound
turn_sound_done_${team}:
popfd
$original
"@
}

# Loading a save must not carry a previous campaign's announcement into it.
Swap "loc_2D7F4:`n" "loc_2D7F4:`nmov byte [_guest_turn_sound_owner], 0`n"
# Only the enemy-to-player boundary uses this call site. The native round
# routine also services real-time ticks, load and first contact at other sites.
# A skipped player turn leaves the AI phase flag set.
$boundary = "add [ebp-0x4], al`nHOST_HOOK HookRtTurnPreview"
Swap $boundary @"
add [ebp-0x4], al
pushfd
cmp byte [loc_92DDC], 0
jne turn_sound_player_done
cmp byte [loc_92DCC], 0
je turn_sound_player_done
mov byte [_guest_turn_sound_owner], 0
HOST_HOOK HookTurnSound
HOST_HOOK HookTurnOpening
turn_sound_player_done:
popfd
HOST_HOOK HookRtTurnPreview
"@
# Interrupt handoffs also return control outside the ordinary round boundary.
foreach ($next in 'cmp byte [loc_92DCD], 0x0','mov edx, 0x14') {
    $skip = if ($next.StartsWith('cmp')) { 'turn_press_resume' } else { 'turn_press_interrupt' }
    Swap "mov byte [loc_92DCC], 0x1`n$next" "pushfd`ncmp byte [loc_92DCC], 0`njne $skip`ncmp byte [loc_92DCB], 0`nje $skip`nHOST_HOOK HookTurnOpening`n${skip}:`npopfd`nmov byte [loc_92DCC], 0x1`n$next"
}
# The band selection and contextual actions have already handled the release.
# Both the tactical map and the sector overview commit movement here.
Swap "loc_1D233:`ncmp byte [esp+0x14], 0x0" "loc_1D233:`nHOST_HOOK HookTurnMovePress`njc loc_1D2B3`n`ncmp byte [esp+0x14], 0x0"
[IO.File]::WriteAllText($Path, "extern _guest_turn_sound_owner`nextern _HookTurnSound`nextern _HookTurnOpening`nextern _HookTurnMovePress`n" + $source, [Text.Encoding]::ASCII)
