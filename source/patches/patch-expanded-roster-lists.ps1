# Expanded-roster scroll windows for the A.I.M. laptop and office View Team.
# The viewport slot chooses the coordinates, while the campaign slot chooses the soldier and face.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$name, [string]$old, [string]$new) {
    $old = $old.Replace("`r`n", "`n")
    $new = $new.Replace("`r`n", "`n")
    $count = [regex]::Matches($script:source, [regex]::Escape($old)).Count
    if ($count -ne 1) { throw "Expanded roster lists: '$name' expected one match, found $count." }
    $script:source = $script:source.Replace($old, $new)
}

Swap 'capture A.I.M. portrait wells' @"
call loc_532BC
mov ebx, 0xf
mov [loc_229D18], eax
ACTION_CALL
call loc_46B1C
"@ @"
call loc_532BC
HOST_HOOK HookExpandedAimBackground
mov ebx, 0xf
mov [loc_229D18], eax
ACTION_CALL
call loc_46B1C
"@

# The portrait's original right-button path advanced one profile and repeated
# while held. Keep the existing portrait hit test and left-button interview.
$portraitRight = [regex]::Match($source, '(?s)(?<=loc_20934:\ntest cl, 0x2\nACTION_CONDITIONAL_JUMP_FORWARD\njz near loc_20E31\n)mov eax, loc_22A3FC\n.*?(?=loc_2098B:)')
if (!$portraitRight.Success) { throw 'A.I.M. gallery: missing native portrait right-click branch.' }
Swap 'A.I.M. portrait gallery' $portraitRight.Value @"
ACTION_CALL
call loc_67C68
HOST_HOOK HookAimGridOpen
aim_grid_poll:
xor eax, eax
ACTION_CALL
call loc_678E8
HOST_HOOK HookAimGridPoll
test eax, eax
jz aim_grid_poll
push eax
ACTION_CALL
call loc_67C54
ACTION_CALL
call loc_67C68
HOST_HOOK HookAimGridClose
pop eax
cmp eax, 1
je aim_grid_done
sub eax, 2
mov [loc_22A044], al
ACTION_CALL
call loc_21648
aim_grid_done:
jmp loc_20E31

"@
Swap 'A.I.M. redraw' @"
loc_21B51:
xor bl, bl
"@ @"
loc_21B51:
HOST_HOOK HookExpandedAimPrepare
xor bl, bl
"@

Swap 'A.I.M. input' @"
mov ecx, 0x46
xor eax, eax
mov ebx, 0x40
ACTION_CALL
call loc_678E8
xor dh, dh
"@ @"
mov ecx, 0x46
xor eax, eax
mov ebx, 0x40
ACTION_CALL
call loc_678E8
HOST_HOOK HookExpandedAimInput
jnz near loc_20E31
xor dh, dh
"@

Swap 'A.I.M. exit' @"
cmp byte [esp+0x8c], 0x0
ACTION_CONDITIONAL_JUMP_BACKWARD
jz near loc_201DC
mov edx, 0x4b0
"@ @"
cmp byte [esp+0x8c], 0x0
ACTION_CONDITIONAL_JUMP_BACKWARD
jz near loc_201DC
HOST_HOOK HookExpandedAimClear
mov edx, 0x4b0
"@

Swap 'A.I.M. hover right x' @"
loc_20A32:
mov esi, 0x11c
"@ @"
loc_20A32:
mov esi, [_guest_expanded_aim_right_x]
"@

Swap 'A.I.M. portrait right x' @"
loc_211C6:
mov ecx, 0x11c
"@ @"
loc_211C6:
mov ecx, [_guest_expanded_aim_right_x]
"@

Swap 'A.I.M. popup right x' @"
loc_2221E:
mov ebp, 0x11c
"@ @"
loc_2221E:
mov ebp, [_guest_expanded_aim_right_x]
"@

Swap 'A.I.M. name right x' @"
loc_2323A:
mov eax, 0x11c
"@ @"
loc_2323A:
mov eax, [_guest_expanded_aim_right_x]
"@

Swap 'A.I.M. portrait cache lookup' @"
lea eax, [ebx*4+0x0]
test edi, edi
ACTION_CONDITIONAL_JUMP_FORWARD
jz loc_2122F
"@ @"
lea eax, [ebx*4+0x0]
HOST_HOOK HookExpandedAimPicture
jz near loc_212CF
test edi, edi
ACTION_CONDITIONAL_JUMP_FORWARD
jz loc_2122F
"@

Swap 'A.I.M. portrait labels' @"
lea ebx, [eax+0x1d]
mov edi, ecx
mov eax, 0x18
shl edi, 0x9
"@ @"
lea ebx, [eax+0x1d]
mov edi, ecx
mov eax, 0x18
HOST_HOOK HookExpandedAimName
shl edi, 0x9
"@

Swap 'A.I.M. refresh newly hired portrait' @"
mov eax, esi
xor edx, edx
xor bl, bl
ACTION_CALL
call loc_21198
"@ @"
HOST_HOOK HookExpandedAimHire
jnz expanded_aim_hire_drawn
mov eax, esi
xor edx, edx
xor bl, bl
ACTION_CALL
call loc_21198
expanded_aim_hire_drawn:
"@

Swap 'A.I.M. visible click count' @"
mov edi, [esp+0x74]
mov al, [loc_93EB0]
cmp eax, edi
"@ @"
mov edi, [esp+0x74]
mov al, [loc_93EB0]
HOST_HOOK HookExpandedAimCount
cmp eax, edi
"@

Swap 'A.I.M. portrait mouse target' @"
add edx, eax
mov [esp+0x7c], edx
cmp byte [edx+0x182], 0x0
"@ @"
add edx, eax
HOST_HOOK HookExpandedAimTarget
jz near loc_20CAC
mov [esp+0x7c], edx
cmp byte [edx+0x182], 0x0
"@

Swap 'A.I.M. confirmed dismiss' @"
mov al, [esp+0x74]
mov ecx, 0x19
ACTION_CALL
call loc_5097C
"@ @"
mov al, [esp+0x74]
HOST_HOOK HookExpandedAimDismiss
mov ecx, 0x19
ACTION_CALL
call loc_5097C
"@

Swap 'A.I.M. cancel pending hire' @"
mov al, [esp+0x74]
ACTION_CALL
call loc_5097C
"@ @"
mov al, [esp+0x74]
HOST_HOOK HookExpandedAimDismiss
ACTION_CALL
call loc_5097C
"@

Swap 'A.I.M. dismiss dialogue portrait' @"
mov edi, [esp+0x7c]
push dword loc_90410
mov ebx, [esp+0x8c]
"@ @"
mov edi, [esp+0x7c]
HOST_HOOK HookExpandedAimDismissPortrait
push dword loc_90410
mov ebx, [esp+0x8c]
"@

Swap 'A.I.M. dossier actor' @"
mov al, [esp+0x10]
push 0x27
shl eax, 0x9
"@ @"
mov al, [esp+0x10]
HOST_HOOK HookExpandedAimDismiss
push 0x27
shl eax, 0x9
"@

Swap 'View Team viewport initialization' @"
mov eax, [loc_229FA4]
ACTION_CALL
call loc_36090
mov edx, 0xffffffff
mov eax, loc_FA958
"@ @"
mov eax, [loc_229FA4]
ACTION_CALL
call loc_36090
HOST_HOOK HookExpandedViewEnter
expanded_view_draw:
mov edx, 0xffffffff
mov eax, loc_FA958
"@

Swap 'View Team card mapping' @"
mov [esp+0x18], eax
mov ebp, esi
cmp byte [esi+0x182], 0x0
"@ @"
mov [esp+0x18], eax
mov ebp, esi
HOST_HOOK HookExpandedViewCard
jz near loc_4C54B
cmp byte [esi+0x182], 0x0
"@

Swap 'View Team scrollbar painting' @"
loc_4C7AA:
ACTION_CALL
call loc_51178
"@ @"
loc_4C7AA:
HOST_HOOK HookExpandedViewFinish
jnz near expanded_view_resume
ACTION_CALL
call loc_51178
"@

Swap 'View Team mouse loop' @"
mov ebx, 0x1
xor edx, edx
loc_4CE22:
mov eax, edx
ACTION_CALL
call loc_678E8
"@ @"
expanded_view_resume:
mov ebx, 0x1
xor edx, edx
loc_4CE22:
mov eax, edx
ACTION_CALL
call loc_678E8
HOST_HOOK HookExpandedViewInput
jnz near expanded_view_draw
"@

Swap 'View Team scrollbar intercept' @"
loc_4CE71:
test [loc_229CF4], ebx
ACTION_CONDITIONAL_JUMP_FORWARD
jnz loc_4CE88
test byte [loc_229CF4], 0x2
"@ @"
loc_4CE71:
HOST_HOOK HookExpandedViewClick
jnz expanded_view_right_click
test [loc_229CF4], ebx
ACTION_CONDITIONAL_JUMP_FORWARD
jnz loc_4CE88
expanded_view_right_click:
test byte [loc_229CF4], 0x2
"@

$hooks = @(
    'HookExpandedAimBackground',
    'HookExpandedAimPrepare',
    'HookAimGridOpen',
    'HookAimGridPoll',
    'HookAimGridClose',
    'HookExpandedAimInput',
    'HookExpandedAimClear',
    'HookExpandedAimPicture',
    'HookExpandedAimName',
    'HookExpandedAimHire',
    'HookExpandedAimCount',
    'HookExpandedAimTarget',
    'HookExpandedAimDismiss',
    'HookExpandedAimDismissPortrait',
    'HookExpandedViewEnter',
    'HookExpandedViewCard',
    'HookExpandedViewFinish',
    'HookExpandedViewInput',
    'HookExpandedViewClick',
    'guest_expanded_aim_right_x'
)
$externs = ($hooks | ForEach-Object { "extern _$_" }) -join "`n"
[IO.File]::WriteAllText($Path, $externs + "`n" + $source, [Text.Encoding]::ASCII)
