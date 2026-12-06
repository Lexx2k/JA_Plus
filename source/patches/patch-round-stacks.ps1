# Rounds from a stack: a stack of grenades or mortar shells dropped on an unloaded launcher or mortar
# loads one piece and leaves the rest on the pointer, and records of stackable items that still say
# "one item" (units 99, written while the mortar shell was not stackable) become one piece. The logic
# is in host-mods-weapons.c (section "rounds from a stack"); one HOST_HOOK line per place:
#   HookStackAttachAllow     loc_4A970  may the pointer's item go on the attachment place: ZF = 1 lets
#                                       a stack through to the recipe search (onto an unloaded
#                                       launcher or mortar, or one loaded with the same item)
#   HookStackAttachTeam      team screen: the pointer's item goes on the attachment place (ebp = man)
#   HookStackAttachTactical  tactical inventory: the same (esi = man)
#   HookStackMapRecord       loc_2ED97  a map record was read into the ground items
#   HookStackSettle          ground items of a sector restored (loc_2BD68 loop end); end of a quick
#                            load and of a slot/day load (after HookCampaignLoad)
# Apply after patch-micky.ps1.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookStackAttachAllow')) { throw 'Round stack patch: already applied to this listing.' }

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $needle = $needle.Replace("`r`n", "`n"); $replacement = $replacement.Replace("`r`n", "`n")
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "Round stack patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

Swap 'attachment place: a stack onto an unloaded launcher' @'
loc_4A970:
cmp byte [edi+0x3], 0x0
'@ @'
loc_4A970:
HOST_HOOK HookStackAttachAllow
jz near loc_4A9CA
cmp byte [edi+0x3], 0x0
'@

Swap 'team screen: load the attachment' @'
mov al, [loc_222B68]
mov [ebp+0x3], al
mov al, [loc_222B69]
mov [ebp+0x4], al
mov al, [loc_222B6A]
mov [ebp+0x5], al
'@ @'
HOST_HOOK HookStackAttachTeam
'@

Swap 'tactical inventory: load the attachment' @'
mov al, [loc_222B68]
mov [esi+0x3], al
mov al, [loc_222B69]
mov [esi+0x4], al
mov al, [loc_222B6A]
mov [esi+0x5], al
'@ @'
HOST_HOOK HookStackAttachTactical
'@

Swap 'map record read' @'
mov eax, [esp+0x60]
mov ecx, [loc_92F54]
ACTION_CALL
call loc_758AD
mov eax, [esp+0x5c]
mov bh, [eax+loc_EB163]
'@ @'
mov eax, [esp+0x60]
mov ecx, [loc_92F54]
ACTION_CALL
call loc_758AD
HOST_HOOK HookStackMapRecord
mov eax, [esp+0x5c]
mov bh, [eax+loc_EB163]
'@

Swap 'sector ground items restored' @'
mov eax, loc_EB160
mov ecx, [loc_92F54]
ACTION_CALL
call loc_758AD
mov eax, [loc_92F54]
ACTION_CALL
call loc_75A77
mov eax, 0x1
'@ @'
mov eax, loc_EB160
mov ecx, [loc_92F54]
ACTION_CALL
call loc_758AD
HOST_HOOK HookStackSettle
mov eax, [loc_92F54]
ACTION_CALL
call loc_75A77
mov eax, 0x1
'@

Swap 'save loaded' "HOST_HOOK HookCampaignLoad`n" "HOST_HOOK HookCampaignLoad`nHOST_HOOK HookStackSettle`n" 2

# DG tag 32 is a single mortar shell. Skip the stale count label in equipment
# wells (preparation, inventory and stash) and on the tactical belt.
Swap 'equipment slot count' @'
mov eax, [esp+0x29]
sar eax, 0x18
cmp eax, 0x63
ACTION_CONDITIONAL_JUMP_FORWARD
jge near loc_4AF0E
'@ @'
mov eax, [esp+0x29]
sar eax, 0x18
HOST_HOOK HookStackSlotCount
jz near loc_4AF0E
cmp eax, 0x63
ACTION_CONDITIONAL_JUMP_FORWARD
jge near loc_4AF0E
'@

Swap 'tactical belt count' @'
movsx edx, byte [edx+0x1]
cmp edx, 0x63
ACTION_CONDITIONAL_JUMP_FORWARD
jge near loc_55E70
'@ @'
movsx edx, byte [edx+0x1]
HOST_HOOK HookStackBeltCount
jz near loc_55E70
cmp edx, 0x63
ACTION_CONDITIONAL_JUMP_FORWARD
jge near loc_55E70
'@

$hooks = 'HookStackAttachAllow', 'HookStackAttachTeam', 'HookStackAttachTactical', 'HookStackMapRecord', 'HookStackSettle', 'HookStackSlotCount', 'HookStackBeltCount'
$head = ($hooks | ForEach-Object { "extern _$_" }) -join "`n"
[IO.File]::WriteAllText($Path, $head + "`n" + $source, [Text.Encoding]::ASCII)
