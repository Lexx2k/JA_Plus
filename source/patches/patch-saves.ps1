# Campaign save lists for the office and the tactical screen. Host side: host-mods-saves.c.
#
# The game has a tactical save, quick.sav (loc_2D880 writes it, "Save day in progress?";
# loc_2C898 reads it), and office saves between days (loc_4EBC8 writes, loc_4E964 reads, the list
# loc_4D798 picked game0.sav-game9.sav). The host groups native saves by campaign. Each campaign
# has a dedicated quicksave (slot 1) and a scrollable list of manual saves.
#
#  1. loc_2D880 is wrapped: after every tactical save the host copies the set into the slot chosen
#     in the list, or into slot 1 (Alt-S, the question when the game is left).
#  2. Alt-S on the tactical screen saves into slot 1 without asking; Alt-R (or Alt-L) loads slot 1.
#  3. A slot list in the look of the options screen (darkened map, the game's own lettering):
#     F11 = save into a slot, F12 = load a slot, and "Save" / "Load" on the
#     options screen (OPT button, F10) open the same lists.
#     Saving into a chosen slot skips "Save day in progress?": choosing the slot is the answer.
#     "Quick Restore" on the options screen is also offered when only slots exist.
#  4. The office's Save and Load open the same picker in place of loc_4D798.
#     Alt-S in the office saves into the active campaign's quick slot.
#  5. Loading goes where the save was made: a tactical save loaded in the office leaves the office
#     the way the bed does and loc_4FB94 resumes that day (ebx = 1, loc_107BC(1)); an office save
#     loaded on the tactical screen is put in place of OFFICE.SAV and the day is aborted
#     (loc_92E74), after which loc_4FB94 reads OFFICE.SAV and returns to the office.
#  6. Before the main menu nothing is asked any more ("Continue last day in progress?" is gone);
#     Continue Game is offered when a slot holds a save and loads the latest one. After the menu's
#     fade it hides the pointer and clears the screen, as Start New Game does: otherwise the loader
#     sets the tactical palette while the menu picture is still in the buffer and shows it in the
#     wrong colours for a moment.
#
# Every site is a HOST_HOOK line (source\host\host-hook.h); the slot list itself (drawing, the
# input loop, opening and closing it on the tactical screen and in the office) is in the Hook*
# functions at the end of host-mods-saves.c. The F11 / F12 dispatch keeps its compares in the
# listing (patch-group.ps1 anchors on them). The timer checkpoints the former assembly made before
# its calls are host_guest_checkpoint calls in the C code (source\host\host-hook.h).
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $needle = $needle.Replace("`r`n", "`n"); $replacement = $replacement.Replace("`r`n", "`n")
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "Saves patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

if ($source.Contains('HOST_HOOK HookSavesBefore')) { throw 'Saves patch: already applied.' }

# loc_2F800 returns fclose's status. Return -1 on a failed open before its first fwrite.
Swap 'current sector file open' "call loc_38370`nmov eax, loc_100A18`nmov ebp, loc_100A18`n" `
    "call loc_38370`ntest eax, eax`njnz saves_sector_opened`nmov eax, -1`njmp saves_sector_done`nsaves_sector_opened:`nmov eax, loc_100A18`nmov ebp, loc_100A18`n"
Swap 'current sector file return' "call loc_75A77`nadd esp, 0x1c`npop ebp`npop edi`npop esi`npop edx`npop ecx`npop ebx`nret `nalign 4`nloc_2F928:" `
    "call loc_75A77`nsaves_sector_done:`nadd esp, 0x1c`npop ebp`npop edi`npop esi`npop edx`npop ecx`npop ebx`nret `nalign 4`nloc_2F928:"
Swap 'quick save open failure' "call loc_2F800`nmov eax, loc_90758`nACTION_CALL`ncall loc_38370`nxor edx, edx`n" `
    "call loc_2F800`ntest eax, eax`njnz saves_quick_failed`nmov eax, loc_90758`nACTION_CALL`ncall loc_38370`ntest eax, eax`njnz saves_quick_opened`nsaves_quick_failed:`nmov byte [loc_92DE1], 0`nmov eax, -1`njmp loc_2E72A`nsaves_quick_opened:`nxor edx, edx`n"
Swap 'sector save error during quit' "loc_4E7F7:`nmov eax, 0x3`n" `
    "loc_4E7F7:`nHOST_HOOK HookSavesSectorError`njc loc_4E81D`nmov eax, 0x3`n"

Swap 'quick save wrapper' @"
loc_2D880:
push ebx
push ecx
push edx
push 0x0

"@ @"
loc_2D880:
HOST_HOOK HookSavesBefore
ACTION_CALL
call saves_game_save
HOST_HOOK HookSavesAfter
ret
saves_game_save:
push ebx
push ecx
push edx
push 0x0

"@

Swap 'save question' @"
mov eax, loc_9A09D
push 0x0
xor ecx, ecx
xor ebx, ebx
ACTION_CALL
call loc_278A0

"@ @"
mov eax, loc_9A09D
push 0x0
xor ecx, ecx
xor ebx, ebx
ACTION_CALL
call saves_question

"@

Swap 'Alt-S' @"
loc_138DC:
ACTION_CALL
call loc_2D880

"@ @"
loc_138DC:
ACTION_CALL
HOST_HOOK HookSavesQuick

"@

Swap 'Alt-R' @"
loc_138A5:
mov eax, loc_902FC
ACTION_CALL
call loc_4707C
test eax, eax

"@ @"
loc_138A5:
ACTION_CALL
HOST_HOOK HookSavesQuickRestore
test eax, eax

"@

# Alt-L loads slot 1 as well (Alt-R is taken by some overlay software, e.g. NVIDIA's performance
# overlay, before the game sees it). The game's own Alt-L (loc_1393F) is a developer cheat that heals
# the selected merc, active only in its debug mode (loc_955E9 >> 24 == 4); outside that mode it did
# nothing and now goes to the Alt-R code.
Swap 'Alt-L' "loc_1393F:`nmov eax, [loc_955E9]`nsar eax, 0x18`ncmp eax, 0x4`nACTION_CONDITIONAL_JUMP_FORWARD`njnz near loc_1409B`n" `
    "loc_1393F:`nmov eax, [loc_955E9]`nsar eax, 0x18`ncmp eax, 0x4`nACTION_CONDITIONAL_JUMP_FORWARD`njnz near loc_138A5`n"

Swap 'F11 and F12' @"
loc_1355B:
test al, al
ACTION_CONDITIONAL_JUMP_FORWARD
jnz near loc_139BE
ACTION_CALL
call loc_560F4

"@ @"
loc_1355B:
test al, al
ACTION_CONDITIONAL_JUMP_FORWARD
jnz near loc_139BE
ACTION_CALL
call loc_560F4
cmp al, 0x57
jz near saves_key_save
cmp al, 0x85
jz near saves_key_save
cmp al, 0x58
jz near saves_key_load
cmp al, 0x86
jz near saves_key_load

"@

Swap 'options screen: quick save' @"
ACTION_CALL
call loc_2D880
ACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD
jmp loc_4BA99

"@ @"
mov eax, 0x1
jmp saves_options_picker

"@

Swap 'options screen: quick restore' @"
loc_4BA8F:
mov eax, 0x1
ACTION_CALL
call loc_2C898

"@ @"
loc_4BA8F:
xor eax, eax
saves_options_picker:
ACTION_CALL
HOST_HOOK HookOptionsPicker
test eax, eax
ACTION_CONDITIONAL_JUMP_BACKWARD
jnz near saves_options_resume

"@

# The Settings stack frame is still in place after its picker closes. Re-enter
# the native prologue after the stack allocation to restore its map and pointer state.
Swap 'options screen: resume after cancel' @"
cmp byte [loc_92DCC], 0x0
ACTION_CONDITIONAL_JUMP_FORWARD
jz near loc_4BA99

"@ @"
saves_options_resume:
cmp byte [loc_92DCC], 0x0
ACTION_CONDITIONAL_JUMP_FORWARD
jz near loc_4BA99

"@

Swap 'options screen: restore offered' @"
mov eax, loc_90C40
mov [loc_92E4F], dl
ACTION_CALL
call loc_4707C

"@ @"
mov eax, loc_90C40
mov [loc_92E4F], dl
ACTION_CALL
call loc_4707C
HOST_HOOK HookSavesOrAny

"@

# The office: its own list loc_4D798 (eax 1 save, 0 load) is the host's list now.
Swap 'office list' @"
loc_4D798:
push ebx
push ecx
push edx
push esi
push edi
push ebp
sub esp, 0x18
mov esi, eax

"@ @"
loc_4D798:
ACTION_CALL
HOST_HOOK HookSavesOffice
ret
saves_office_list_unused:
push ebx
push ecx
push edx
push esi
push edi
push ebp
sub esp, 0x18
mov esi, eax

"@

Swap 'office save written' @"
mov eax, loc_28EE19
xor edx, edx
mov cl, 0x1
ACTION_CALL
call loc_4EBC8

"@ @"
mov eax, loc_28EE19
xor edx, edx
mov cl, 0x1
ACTION_CALL
call loc_4EBC8
HOST_HOOK HookSavesOfficeStored

"@

Swap 'office load' @"
ACTION_CALL
call loc_4E700

"@ @"
ACTION_CALL
call loc_4E700
HOST_HOOK HookSavesOfficeResume
jnz near saves_office_resume

"@

Swap 'office Alt-S' @"
ACTION_CALL
call loc_560F4
mov [loc_284F09], al
cmp al, 0x2d

"@ @"
ACTION_CALL
call loc_560F4
mov [loc_284F09], al
cmp al, 0x1f
jz near saves_office_quick
cmp al, 0x2d

"@

Swap 'day loop after the office' @"
ACTION_CALL
call loc_4EE64
mov ecx, eax

"@ @"
ACTION_CALL
call loc_4EE64
mov ecx, eax
HOST_HOOK HookSavesDayResume

"@

# The main menu: no question before it; Continue Game offered for any slot, loading the latest.
Swap 'before the main menu' @"
mov eax, loc_90C40
mov [esp+0xc], ebx
ACTION_CALL
call loc_4707C
test eax, eax
ACTION_CONDITIONAL_JUMP_FORWARD
jz loc_50038
ACTION_CALL
call loc_4FF00

"@ @"
mov [esp+0xc], ebx
xor eax, eax

"@

Swap 'start a distinct campaign after new-game setup' @"
xor eax, eax
mov bl, 0x1
ACTION_CALL
call loc_4FB94
"@ @"
HOST_HOOK HookSavesNewGame
xor eax, eax
mov bl, 0x1
ACTION_CALL
call loc_4FB94
"@

Swap 'Continue Game offered' @"
loc_4FDB8:
push edx
sub esp, 0xc

"@ @"
loc_4FDB8:
HOST_HOOK HookSavesAnyGame
ret
saves_any_game_unused:
push edx
sub esp, 0xc

"@

Swap 'Continue Game' @"
mov eax, [esp+0x11]
sar eax, 0x18
mov dl, 0x1
ACTION_CALL
call loc_4FB94

"@ @"
ACTION_CALL
call loc_67BF0
mov ebx, 0xfa00
mov eax, [loc_95678]
xor edx, edx
ACTION_CALL
call loc_756A0
ACTION_CALL
HOST_HOOK HookSavesContinue
test edx, edx
jz saves_continue_go
mov eax, edx
mov edx, 0x1
ACTION_CALL
call loc_4E964
xor eax, eax
saves_continue_go:
mov dl, 0x1
ACTION_CALL
call loc_4FB94

"@

# The original selector uses two 24-byte strings in both its initial draw and its hover redraw.

$head = @"
extern _HookSavesBefore
extern _HookSavesAfter
extern _HookSavesSectorError
extern _HookSavesQuestion
extern _HookSavesTactical
extern _HookOptionsPicker
extern _HookSavesQuick
extern _HookSavesQuickRestore
extern _HookSavesOrAny
extern _HookSavesOffice
extern _HookSavesOfficeStored
extern _HookSavesOfficeQuick
extern _HookSavesOfficeResume
extern _HookSavesDayResume
extern _HookSavesAnyGame
extern _HookSavesContinue
extern _HookSavesNewGame

"@

$tail = @"

; in place of loc_278A0 ("Save day in progress?"): no question when the slot list already asked
saves_question:
HOST_HOOK HookSavesQuestion
jz near loc_278A0
ret 0x20

saves_key_save:
ACTION_CALL
call loc_53660
mov eax, 0x1
ACTION_CALL
HOST_HOOK HookSavesTactical
ACTION_UNCONDITIONAL_JUMP
jmp loc_1409B
saves_key_load:
ACTION_CALL
call loc_53660
xor eax, eax
ACTION_CALL
HOST_HOOK HookSavesTactical
ACTION_UNCONDITIONAL_JUMP
jmp loc_1409B

; office, Alt-S: the save button's code (loc_4F1CA) with the quick slot instead of the list
saves_office_quick:
HOST_HOOK HookSavesOfficeQuick
ACTION_UNCONDITIONAL_JUMP
jmp loc_4F1CA

; office, a tactical save was loaded: leave the office as the door does (loc_4F466), returning 4
; (the bed's value) to loc_4FB94, which resumes the day (HookSavesDayResume)
saves_office_resume:
mov ebx, 0x4
mov edx, 0x4b0
xor eax, eax
mov ecx, 0x100
ACTION_CALL
call loc_5C858
push 0x0
mov eax, loc_EDA08
mov [esp+0x20], ebx
mov bl, 0x1
xor edx, edx
mov [esp+0x34], bl
mov ebx, 0x38
ACTION_CALL
call loc_52908
ACTION_UNCONDITIONAL_JUMP
jmp loc_4F4A8

"@
[IO.File]::WriteAllText($Path, $head.Replace("`r`n", "`n") + $source + $tail.Replace("`r`n", "`n"), [Text.Encoding]::ASCII)
