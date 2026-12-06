# Scroll speed steps: the "Fast Scroll" entry of the tactical options screen (loc_4B788, F10 or
# OPT) becomes "Scroll Speed" with five steps; a click goes to the next step, after 5 comes 1.
# (applies on top of every other patch, after patch-zoom.ps1; host part: the HookScroll* functions in
# host-zoom.c, which do the scroll steps; the options screen helpers stay here, patch-options.ps1
# and patch-options2.ps1 build on them)
#
# The original. The map always scrolls by one tile per scroll step: loc_229D0C = 16 pixels
# horizontally, loc_229D10 = 14 pixels vertically, set once by the game's initialisation (after loc_3787F,
# with the option defaults)
# and never changed. The edge test (loc_14201 / loc_14459 .. loc_146DD: pointer at x < 1, x > 318,
# y < 1, y > 198) and the arrow keys (loc_137F1 .. loc_13850, one step per key event) put +-16 /
# +-14 into loc_9344D / loc_9344C; loc_1EDAC adds them to the scroll position loc_229CF8 /
# loc_229CFC (and the top-left tile number loc_229D2C), loc_24830 clamps the position to the
# sector, and loc_1EDAC sets the scroll pause loc_229D44 to 70 ms (counted down by 10 every 10 ms
# in the timer callback loc_5EE98). Fast Scroll (option byte 2, loc_1163BA) only decides whether
# that pause is waited for (loc_1476F): OFF = one tile per 70 ms (14.3 tiles a second, measured
# 69-72 ms in this host), ON = one tile per pass of the tactical loop, which in this host is
# 2-25 ms (measured 210-420 tiles a second at 1x; the 42-tile range of a sector in 0.2 s).
# There is no speed between the two.
#
# The steps (option byte value -> shown step, pause between tiles at 1x):
#   0 -> 1   70 ms  (14 tiles/s)  original OFF, unchanged
#   2 -> 2   50 ms  (20 tiles/s)
#   3 -> 3   30 ms  (33 tiles/s)
#   4 -> 4   20 ms  (50 tiles/s)
#   1 -> 5   no pause, one tile per loop pass: original ON, unchanged
# The byte keeps 0 = OFF and 1 = ON, so old saves and the office options screen (which shows a
# two-state switch) keep working; the faster original setting stays the top step because it is
# the fastest possible (one tile per frame). The click order is 0, 2, 3, 4, 1, 0.
#
# Zoomed out (patch-zoom.ps1: loc_229CBC / loc_229CC0 are the logical view in pixels, zoom_n_w /
# zoom_n_h the mode's own 1x map area): each scroll step moves view/area tiles on average in
# each direction (an accumulator keeps the fraction), and for steps 1-4 it also makes up for the
# time a slow zoomed-out redraw adds to the pause (elapsed / pause, from the game's ms counter
# loc_92EFC, at most pause + 100 ms counted). So a step moves the view about the same distance on
# the screen per second at every zoom level. At 1x everything takes the original path. Step 5 is
# per loop pass at every level (moves view/area tiles per pass).
#
# Saved like the other options: the 0x14-byte block loc_1163B8 is read from and written into the
# save game (loc_758AD reads, loc_75FE3 writes; the quick save and the day save); values 2-4 are kept
# there. (patch-options.ps1 later makes loading ignore the stored block: settings.json wins.)
# The office options screen (loc_4D310) shows byte 2 as its switch: ON for any step 2-5 (instead
# of resetting values other than 0/1 to 0, loc_4D3EC), and its click goes from step 1 to step 5
# and from any other step to step 1.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('SCROLL_SPEED_APPLIED')) { throw 'Scroll patch: already applied.' }
if (!$source.Contains("`nzoom_n_w:`n")) { throw 'Scroll patch: patch-zoom.ps1 is not applied.' }

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$count = 1) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $count) { throw "Scroll patch: '$what' expected $count match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

# Scrolling: the pause is waited for unless the byte is 1 (was: unless it is not 0).
Swap 'pause test' "cmp dword [loc_229D44], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njle loc_14781`ncmp byte [loc_1163BA], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_147A4`n" `
    "cmp dword [loc_229D44], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njle loc_14781`ncmp byte [loc_1163BA], 0x1 ; SCROLL_SPEED_APPLIED`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_147A4`n"
Swap 'scroll call' "loc_14781:`nACTION_CALL`ncall loc_1EDAC`n" "loc_14781:`nACTION_CALL`nHOST_HOOK HookScrollStep`n"
Swap 'pause length' "call loc_24830`nmov esi, 0x46`nmov bh, 0x1`n" "call loc_24830`nHOST_HOOK HookScrollPause`nmov bh, 0x1`n"

# Options screen: the value as shown is 0/1 (colour, shadow, OFF/ON entry), the text of entry 2 is
# the step; the label of entry 2 is "Scroll Speed".
Swap 'value 1' "mov edi, [edx+loc_1163B5]`npush 0x1`nsar edi, 0x18`n" "mov [scroll_entry], edx`nmov edi, [edx+loc_1163B5]`npush 0x1`nsar edi, 0x18`ncmp edi, 0x1`njle scroll_shown_1`nmov edi, 0x1`nscroll_shown_1:`n"
Swap 'value 2' "mov edx, [eax+loc_1163B5]`npush 0x1`nsar edx, 0x18`n" "mov [scroll_entry], eax`nmov edx, [eax+loc_1163B5]`npush 0x1`nsar edx, 0x18`ncmp edx, 0x1`njle scroll_shown_2`nmov edx, 0x1`nscroll_shown_2:`n"
Swap 'value 3' "mov eax, [esi+loc_1163B5]`npush 0x1`nsar eax, 0x18`npush eax`nadd eax, 0x48`n" "mov [scroll_entry], esi`nmov eax, [esi+loc_1163B5]`npush 0x1`nsar eax, 0x18`ncmp eax, 0x1`njle scroll_shown_3`nmov eax, 0x1`nscroll_shown_3:`npush eax`nadd eax, 0x48`n"
Swap 'value 4' "mov eax, [esi+loc_1163B5]`nsar eax, 0x18`nadd eax, 0x48`n" "mov [scroll_entry], esi`nmov eax, [esi+loc_1163B5]`nsar eax, 0x18`ncmp eax, 0x1`njle scroll_shown_4`nmov eax, 0x1`nscroll_shown_4:`nadd eax, 0x48`n"
Swap 'value texts' "add eax, loc_999CF`n" "add eax, loc_999CF`ncall scroll_value_text`n" 4
Swap 'label 1' "mov edx, [loc_95678]`nadd eax, loc_9675F`nACTION_CALL`ncall loc_358D0`ncmp byte [edi+loc_1163B8], 0x0`n" "mov edx, [loc_95678]`nadd eax, loc_9675F`ncall scroll_label`nACTION_CALL`ncall loc_358D0`ncmp byte [edi+loc_1163B8], 0x0`n"
Swap 'label 2' "add eax, loc_9675F`nACTION_CALL`ncall loc_358D0`ncmp byte [esi+loc_1163B8], 0x0`n" "add eax, loc_9675F`ncall scroll_label`nACTION_CALL`ncall loc_358D0`ncmp byte [esi+loc_1163B8], 0x0`n"
Swap 'label 3' "mov ecx, ebp`nadd eax, loc_9675F`n" "mov ecx, ebp`nadd eax, loc_9675F`ncall scroll_label`n"
Swap 'click' "mov ch, [esi+loc_1163B8]`nmov edx, [esp+0x1a]`nxor ch, 0x1`n" "mov ch, [esi+loc_1163B8]`nmov edx, [esp+0x1a]`ncall scroll_click`n"

# Office options screen: two-state switch for byte 2.
Swap 'office click' "mov ah, [esi+loc_1163B8]`nxor ah, 0x1`n" "mov ah, [esi+loc_1163B8]`ncall scroll_office_click`n"
Swap 'office switch' "loc_4D3EC:`nmovsx si, byte [eax+loc_1163B8]`n" "loc_4D3EC:`ncmp eax, 0x2`njne scroll_office_other`ncmp byte [loc_1163BA], 0x0`nsetne dl`nmovsx si, dl`njmp loc_4D40B`nscroll_office_other:`nmovsx si, byte [eax+loc_1163B8]`n"

$endMark = "zoom_snapshot_done:`npopad`npopfd`nret`n"
$code = @'
; ---- scroll speed steps (patch-scroll.ps1; the steps themselves: HookScrollStep, HookScrollPause in host-zoom.c) ----
; shown step per option byte value
scroll_names:
db '1', 0, 0, 0, '5', 0, 0, 0, '2', 0, 0, 0, '3', 0, 0, 0, '4', 0, 0, 0
; click: next option byte value
scroll_next:
db 2, 0, 3, 4, 1
align 4
scroll_entry:
dd 0

; eax = text of an option value; entry 2 shows its step
scroll_value_text:
cmp dword [scroll_entry], 0x2
jne scroll_value_text_done
push edx
movzx edx, byte [loc_1163BA]
cmp edx, 0x4
jbe scroll_value_text_ok
xor edx, edx
scroll_value_text_ok:
lea eax, [scroll_names+edx*4]
pop edx
scroll_value_text_done:
ret

; eax = label text; entry 2 is renamed
scroll_label:
cmp eax, loc_9675F+2*0xc
jne scroll_label_done
HOST_HOOK HookScrollLabelText
scroll_label_done:
ret

; ch = option byte of entry esi -> its new value (other entries: ON <-> OFF)
scroll_click:
cmp esi, 0x2
je scroll_click_speed
xor ch, 0x1
ret
scroll_click_speed:
push eax
movzx eax, ch
cmp eax, 0x4
jbe scroll_click_ok
xor eax, eax
scroll_click_ok:
mov ch, [scroll_next+eax]
pop eax
ret

; office switch: ah = option byte of entry esi -> its new value (step 1 -> 5, other steps -> 1)
scroll_office_click:
cmp esi, 0x2
je scroll_office_speed
xor ah, 0x1
ret
scroll_office_speed:
test ah, ah
setz ah
ret

'@
$source = "extern _HookScrollStep`nextern _HookScrollPause`nextern _HookScrollLabelText`n" + $source
Swap 'code place' $endMark ($endMark + $code.Replace("`r`n", "`n") + "`n")
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
