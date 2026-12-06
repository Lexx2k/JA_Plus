# Micky, the travelling dealer of Deadly Games, on the map screen. Host side: host-mods-micky.c.
#
# The game side is small: the map screen (loc_432F4, entered once per day after the office)
# tells the host when it opens, calls it on every pass of its loop, and asks it before the
# day may start; the two save routines and the two load routines call the host after their
# last block. Everything Micky does (lot, panel, talk, bidding, delivery) is host code that
# draws into the game's own 320x200 frame and calls the game's own routines through
# host_guest_call (text, item pictures, the talking face loc_28034, speech, message box, stock).
#
#  1. loc_43343  map screen ready (before its loop)          -> HostMickyDay(day number)
#  2. loc_43352  every pass of the map loop                  -> HostMickyTick()
#  3. loc_43C32  the day is about to start                   -> HostMickyLeave(): 1 = stay
#  4. quick save / slot save, after the last block           -> HookCampaignSave
#  5. quick load / slot load, after the last block           -> HookCampaignLoad
#
# The save block is appended to the save file (quick.sav, DAY.SAV, OFFICE.SAV, game<n>.sav);
# a game without this patch ignores it, and a save without it reads as "never met Micky".
#
# Selling to Micky (Deadly Games loc_BFCA8; once patch-micky2.ps1). In Deadly Games the item on the
# pointer is offered to Micky on the mission preparation screen, with the S key or with the "$"
# button of that screen (button 0x11). The counterpart here is the team screen's equipment view
# (loc_4891C: the QTY / AVAILABLE list of the base stock and a merc's slots), where an item taken
# from the list or from a merc is on the pointer (record loc_222B50).
#
#  6. loc_489AC  every pass of the team screen's loop  -> HostMickyTeam(merc shown, 0x63 = none):
#                draws the "$" button and takes a click on it
#  7. loc_48A41  a letter key on the team screen       -> S: HostMickySellKey()
#  8. The map's call to loc_4891C scopes the compact control positions to mission preparation
#     (HostMickyPreparationLayout before and after it); loc_47CF4 applies the matching artwork
#     after the equipment background is decoded (HostMickyPreparationBackground).
#
# Every site is a HOST_HOOK line (source\host\host-hook.h). Campaign stream hooks are in
# host-campaign-save.c and merchant hooks are in host-mods-micky.c.
# The listing is given by -Path (default: temp\out\seg01.inc of the source layout); nothing is appended to ja.asm.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookMickyDay')) { throw 'Micky patch: already applied to this listing.' }

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $needle = $needle.Replace("`r`n", "`n"); $replacement = $replacement.Replace("`r`n", "`n")
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "Micky patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

# A carried item can overlap the animated face while the mouse hotspot is outside it.
# Use the talking routine's existing hide/blit/show path for every such frame.
Swap 'protect carried item during portrait blit' @"
test eax, eax
ACTION_CONDITIONAL_JUMP_FORWARD
jz loc_28586
"@ @"
cmp byte [loc_222B50], 0
jne micky_protect_item_cursor
test eax, eax
ACTION_CONDITIONAL_JUMP_FORWARD
jz loc_28586
micky_protect_item_cursor:
"@

Swap 'map screen ready' @"
loc_43343:
mov eax, loc_22A3FC
ACTION_CALL
call loc_47020

"@ @"
loc_43343:
mov eax, loc_22A3FC
ACTION_CALL
call loc_47020
HOST_HOOK HookMickyDay

"@

Swap 'map loop' @"
loc_43352:
xor eax, eax
ACTION_CALL
call loc_678E8

"@ @"
loc_43352:
xor eax, eax
ACTION_CALL
call loc_678E8
HOST_HOOK HookMickyTick

"@

Swap 'day start' @"
loc_43C32:
cmp byte [esp+0x18], 0x0
ACTION_CONDITIONAL_JUMP_FORWARD
jz near loc_43E07

"@ @"
loc_43C32:
cmp byte [esp+0x18], 0x0
ACTION_CONDITIONAL_JUMP_FORWARD
jz near loc_43E07
HOST_HOOK HookMickyLeave
jnz near loc_43E07

"@

Swap 'quick load' @"
call loc_51508
ACTION_CALL
call loc_2C7D0

"@ @"
call loc_51508
ACTION_CALL
call loc_2C7D0
HOST_HOOK HookCampaignLoad

"@

Swap 'quick save' @"
call loc_51590
ACTION_CALL
call loc_2C834

"@ @"
call loc_51590
ACTION_CALL
call loc_2C834
HOST_HOOK HookCampaignSave

"@

Swap 'slot load' @"
call loc_51508
mov eax, [loc_92F54]

"@ @"
call loc_51508
HOST_HOOK HookCampaignLoad
mov eax, [loc_92F54]

"@

Swap 'slot save' @"
call loc_51590
mov eax, [loc_92F54]

"@ @"
call loc_51590
HOST_HOOK HookCampaignSave
mov eax, [loc_92F54]

"@

# Selling (once patch-micky2.ps1).
Swap 'mission preparation entry and return' @'
call loc_4891C
cmp dword [loc_229FAC], 0x0
'@ @'
call micky2_preparation
cmp dword [loc_229FAC], 0x0
'@

Swap 'equipment background' @'
mov ebx, loc_90BA0
mov edx, _guest_main_dir
mov ecx, [loc_93E60]
mov eax, [loc_92F44]
lea edi, [esp+0x4]
ACTION_CALL
call loc_532BC
mov ebx, 0xa
'@ @'
mov ebx, loc_90BA0
mov edx, _guest_main_dir
mov ecx, [loc_93E60]
mov eax, [loc_92F44]
lea edi, [esp+0x4]
ACTION_CALL
call loc_532BC
HOST_HOOK HookMickyPrepBackground
mov ebx, 0xa
'@

Swap 'team screen loop' @"
loc_489AC:
xor al, al
mov [esp+0xac], al
xor eax, eax
xor ch, ch
ACTION_CALL
call loc_678E8

"@ @"
loc_489AC:
xor al, al
mov [esp+0xac], al
xor eax, eax
xor ch, ch
ACTION_CALL
call loc_678E8
HOST_HOOK HookMickyTeam

"@

Swap 'team screen key' @"
loc_48A41:
movsx eax, al
ACTION_CALL
call loc_754D7

"@ @"
loc_48A41:
movsx eax, al
ACTION_CALL
call loc_754D7
cmp eax, 0x53
jnz micky2_no_key
HOST_HOOK HookMickySellKey
jmp loc_48A9A
micky2_no_key:

"@

$hooks = 'HookMickyDay', 'HookMickyTick', 'HookMickyLeave', 'HookCampaignSave', 'HookCampaignLoad', 'HookMickyTeam', 'HookMickySellKey',
    'HookMickyPrepEnter', 'HookMickyPrepLeave', 'HookMickyPrepBackground'
$head = ($hooks | ForEach-Object { "extern _$_" }) -join "`n"

$tail = @"

; the map's call of loc_4891C (mission preparation), with the compact layout around it
micky2_preparation:
HOST_HOOK HookMickyPrepEnter
call loc_4891C
HOST_HOOK HookMickyPrepLeave
ret
"@
[IO.File]::WriteAllText($Path, $head + "`n`n" + $source + $tail.Replace("`r`n", "`n") + "`n", [Text.Encoding]::ASCII)
