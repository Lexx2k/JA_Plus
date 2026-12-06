param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
function Swap($before, $after, $count = 1) {
    if ([regex]::Matches($script:source, [regex]::Escape($before)).Count -ne $count) {
        throw "Sneak patch anchor mismatch at $before"
    }
    $script:source = $script:source.Replace($before, $after)
}
# The tactical character table is indexed by uppercase ASCII minus one.
Swap "call loc_754D7`ndec eax`ncmp eax, 0x59" "call loc_754D7`ncmp eax, 'Y'`njne sneak_other_key`nHOST_HOOK HookSneakKey`njmp loc_1409B`nsneak_other_key:`ndec eax`ncmp eax, 0x59"
# Native mouse orders read the Shift bit into CL. HookSneakOrder applies the
# selected merc's Y setting at order time, including in the native all-move loop.
Swap "mov ecx, [loc_284F1E]`n" "xor ecx, ecx`n" 3
# The three player movement previews pass the sneak setting on the stack.
foreach ($instruction in 'mov edx, [loc_229D2C]', 'mov ebx, 0x1', 'xor ecx, ecx') {
    Swap "mov eax, [loc_284F1E]`n$instruction`nsar eax, 0x18" "HOST_HOOK HookSneakPreview`n$instruction"
}
Swap "mov [esp+0x10], bl`nmov [esp+0xc], cl`nxor ah, ah" "mov [esp+0x10], bl`nmov [esp+0xd], cl`nHOST_HOOK HookSneakOrder`nmov [esp+0xc], cl`nxor ah, ah"
Swap "mov [ebp+0x1a8], al" "mov [ebp+0x1a8], al`nHOST_HOOK HookSneakOrdered" 2
# The bootprints already identify a sneak order. Skip its legacy frame and keep the requested blit.
Swap "jz loc_3363A`nmov eax, 0x16`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_3363F" "jz loc_3363A`njmp loc_3369C"
# A registered hit breaks cover even if armour absorbs all its health damage.
Swap "loc_394E3:`nmov edx, [esp+0x8]" "loc_394E3:`nHOST_HOOK HookSneakInjury`nmov edx, [esp+0x8]"
Swap "sub [esi+0x183], cl" "sub [esi+0x183], cl`nHOST_HOOK HookSneakInjury"
Swap "mov [edi+0x1ca], bh" "mov [edi+0x1ca], bh`nHOST_HOOK HookSneakPatient"
$source = "extern _HookSneakKey`nextern _HookSneakPreview`nextern _HookSneakOrder`nextern _HookSneakOrdered`nextern _HookSneakInjury`nextern _HookSneakPatient`n" + $source
# DG advances a failed step's feedback timer on movement animation updates.
# Keep JA's roll and hearing dispatch at tile entry. Reuse its feedback block
# with the original wet/strength locals when the animation reaches that count.
Swap "mov ebp, eax`nmov edx, [ebp+0x18f]" "mov ebp, eax`nHOST_HOOK HookSneakNewStep`nmov edx, [ebp+0x18f]"
$begin = "xor eax, eax`nmov al, [ebp+0x17a]`ncmp eax, 0x8`nACTION_CONDITIONAL_JUMP_FORWARD`njge near loc_19D06"
$first = $source.IndexOf($begin)
$last = $source.IndexOf("loc_19D06:", $first)
$feedback = $source.Substring($first, $last - $first)
Swap $feedback @"
movzx eax, byte [ebp+0x17a]
cmp eax, 8
jae loc_19D06
mov eax, 7
ACTION_CALL
call loc_53538
HOST_HOOK HookSneakPending

"@
Swap "mov edi, eax`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_1A1A4" "mov edi, eax`npushad`nHOST_HOOK HookSneakFeedbackTick`njnc sneak_feedback_done`nsub esp, 8`nmov [esp], dl`nmov [esp+4], al`nmov ebp, esi`njmp sneak_feedback_draw`nsneak_feedback_done:`npopad`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_1A1A4"
$source += "`nsneak_feedback_draw:`n" + $feedback.Replace('loc_19D06','sneak_feedback_return') + "sneak_feedback_return:`nadd esp, 8`njmp sneak_feedback_done`n"
Swap "call loc_5CB34`ncmp byte [loc_1163BD], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz sneak_feedback_return" "call loc_5CB34`nHOST_HOOK HookSneakCaptionAllowed`njnc sneak_feedback_return`ncmp byte [loc_1163BD], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz sneak_feedback_return"
$source = "extern _HookSneakCaptionAllowed`nextern _HookSneakNewStep`nextern _HookSneakPending`nextern _HookSneakFeedbackTick`n" + $source
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
