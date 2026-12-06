# Merc swaps: X with the pointer on a merc next to the selected one makes the two change places.
# Host side: the merc swap section of host-mods-autobandage.c (shared with the medics' swaps).
#
# X already invokes loc_40568 (the native exchange). Check that the exchange is a legal step in
# both directions, animate both steps together, then commit the native exchange.
#
#  1. loc_13F06 (X)                       -> HookSwapKey: checks, then swap_pair (C) and loc_40568
#  2. loc_40665: use the same movement AP check for guards as for mercs
#  3. loc_4071E: swap_mercs_charge for both actors (below), then HookSwapWalk (the walk animation)
#  4. loc_4102B: loc_40810 with ebx = 0x6162 answers "a one-step route" (swap_mercs_path_result),
#     with ebx = 0x6163 the route's first step (autobandage_route_result, patch-autobandage.ps1)
#  5. loc_1A6D7: in real time, try the same exchange when the next walking step hits an idle ally.
#
# What stays in the listing: the turn-based gate (a jump to an existing label), swap_mercs_charge
# (enters loc_329BC after its raw-AP cap, in the native routine's own frame) and
# swap_mercs_path_result (in loc_40810's frame).
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookSwapKey')) { throw 'Swap mercs: already applied.' }
function Swap([string]$old, [string]$new) {
    if ([regex]::Matches($script:source, [regex]::Escape($old)).Count -ne 1) {
        throw "Swap mercs: missing or ambiguous native anchor: $old"
    }
    $script:source = $script:source.Replace($old, $new)
}

Swap "loc_13F06:`nmov edx, edi`nmov eax, esi`nACTION_CALL`ncall loc_40568`n" `
     "loc_13F06:`nmov edx, edi`nmov eax, esi`nHOST_HOOK HookSwapKey`n"
Swap "mov dl, [esi+0x17a]`ncmp edx, 0x8`nACTION_CONDITIONAL_JUMP_FORWARD`njge near loc_407AC`n" `
     "mov dl, [esi+0x17a]`ncmp edx, 0x10`nACTION_CONDITIONAL_JUMP_FORWARD`njge near loc_407AC`n"
Swap "mov dl, [edi+0x17a]`nmov cl, al`ncmp edx, 0x8`nACTION_CONDITIONAL_JUMP_FORWARD`njge loc_406F9`nxor edx, edx`n" `
     "mov cl, al`n"
Swap "ACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_4071E`nloc_406F9:`nmov edx, [edi+0x1a2]`nsar edx, 0x18`nand eax, 0xff`ncmp edx, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njge loc_4071E`nmov eax, loc_9951F`nACTION_CALL`ncall loc_27D24`nadd esp, 0xc`npop ebp`npop edi`npop esi`npop ecx`npop ebx`nret `nloc_4071E:`n" `
     "loc_4071E:`n"
Swap "loc_4071E:`nmovsx edx, cl`nmov eax, edi`nxor ebx, ebx`nACTION_CALL`ncall loc_329BC`nmov edx, [esp+0x5]`nmov eax, esi`nxor ebx, ebx`nsar edx, 0x18`nACTION_CALL`ncall loc_329BC`n" `
     "loc_4071E:`nmovsx edx, cl`nmov eax, edi`nxor ebx, ebx`ncall swap_mercs_charge`nmov edx, [esp+0x5]`nmov eax, esi`nxor ebx, ebx`nsar edx, 0x18`ncall swap_mercs_charge`nHOST_HOOK HookSwapWalk`n"
Swap "loc_4102B:`ncmp word [esp+0x40], 0x0`n" `
     "loc_4102B:`ncmp word [esp+0x40], 0x6162`nje swap_mercs_path_result`ncmp word [esp+0x40], 0x6163`nje autobandage_route_result`ncmp word [esp+0x40], 0x0`n"
Swap "loc_1A6D7:`nmov al, [ebp+0x5]`n" `
     "loc_1A6D7:`nHOST_HOOK HookSwapBlockedStep`njz near loc_1A655`nmov al, [ebp+0x5]`n"
Swap "mov eax, [esp+0x8]`nACTION_CALL`ncall loc_1C514`nmov edx, eax`nmov eax, ebp`n" `
     "mov eax, [esp+0x8]`nHOST_HOOK HookSwapConfirmMove`njnz swap_mercs_confirmed`nACTION_CALL`ncall loc_1C514`nswap_mercs_confirmed:`nmov edx, eax`nmov eax, ebp`n"

$code = @'

; The native exchange has already checked both actors' AP, including reserve
; AP. If reserve is needed, enter the standard debit after its raw-AP cap.
swap_mercs_charge:
cmp byte [loc_92DCB], 0
je loc_329BC
cmp dl, [eax+0x1a5]
jle loc_329BC
push ecx
mov ecx, eax
jmp loc_32A25

; The route has been reconstructed in the pathfinder's scratch table. ECX
; points to its first step, whose link is zero only for a one-step route.
swap_mercs_path_result:
movzx ecx, cx                     ; native reconstruction uses only sixteen-bit links
test ecx, ecx
jz loc_410A9
cmp word [ecx*4+loc_284F50], 0
je loc_4109A
jmp loc_410A9
'@

$source = "extern _HookSwapKey`nextern _HookSwapWalk`nextern _HookSwapConfirmMove`nextern _HookSwapBlockedStep`n`n" + $source.TrimEnd("`n") + "`n" + $code.Replace("`r`n", "`n") + "`n"
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
