# Inventory keys (host part: HookInvKey, HookInvFkey in host-mods.c). In the tactical inventory
# (the loop of loc_53A9C, opened with I or the INV button), I closes it again as Escape does, and
# F1..F8 switch to that merc as a click on his portrait does. Every snippet must match once.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookInvKey')) { throw 'Inventory keys patch: already applied.' }

function Swap([string]$what, [string]$needle, [string]$replacement) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne 1) { throw "Inventory keys patch: '$what' expected 1 match, found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

# Extended keys: the scan code (second read) went nowhere; F1..F8 now go to the portrait path.
Swap 'extended key' "jnz loc_53BE4`nACTION_CALL`ncall loc_560F4`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_53C23`n" `
    "jnz loc_53BE4`nACTION_CALL`ncall loc_560F4`nHOST_HOOK HookInvFkey`njz near inv_fkey_portrait`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_53C23`n"
# I as Escape.
Swap 'key I' "loc_53BE4:`nmovsx eax, al`nACTION_CALL`ncall loc_754D7`ncmp eax, 0x1b`n" `
    "loc_53BE4:`nmovsx eax, al`nACTION_CALL`ncall loc_754D7`nHOST_HOOK HookInvKey`ncmp eax, 0x1b`n"
# The translated map key opens the local sector stash. Reuse the native
# held-item warning and redraw the same inventory when the stash closes.
Swap 'inventory sector stash' "HOST_HOOK HookInvKey`ncmp eax, 0x1b" @"
HOST_HOOK HookInvKey
cmp eax, 'M'
jne inventory_other_key
cmp byte [loc_222B50], 0
jne loc_53C09
HOST_HOOK HookInventoryStash
mov eax, esi
ACTION_CALL
call loc_555DC
mov [esp], eax
jmp loc_53B6D
inventory_other_key:
cmp eax, 0x1b
"@
# Where a portrait hit goes on ([esp+0x8] = his slot).
Swap 'portrait hit' "ACTION_CALL`ncall loc_67C0C`ntest eax, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_540FE`nmov eax, [esp+0x8]`nshl eax, 0x9`ncmp byte [eax+loc_FAB13], 0x0`n" `
    "ACTION_CALL`ncall loc_67C0C`ntest eax, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_540FE`ninv_fkey_portrait:`nmov eax, [esp+0x8]`nshl eax, 0x9`ncmp byte [eax+loc_FAB13], 0x0`n"

# In preparation, use the same refresh and gear code as the on-screen arrows.
$prepKey = "jnz loc_48A41`nACTION_CALL`ncall loc_560F4`ncmp al, 0x2d`n"
Swap 'preparation arrows' $prepKey ($prepKey.Replace("cmp al, 0x2d`n", "HOST_HOOK HookPrepArrow`njz near loc_49318`njc near loc_49374`ncmp al, 0x2d`n"))

[IO.File]::WriteAllText($Path, "extern _HookInventoryStash`nextern _HookPrepArrow`nextern _HookInvKey`nextern _HookInvFkey`n" + $source, [Text.Encoding]::ASCII)