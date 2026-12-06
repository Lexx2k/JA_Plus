# The settings screen of the tactical map (host-options-screen.c). Applies after every other patch.
#
# loc_4B788 (F10, O, the OPT button) darkens the map, sets the pointer range and then draws its
# sixteen option lines and runs its loop loc_4BAA4. Now, right after the pointer range is set,
# HookOptionsScreen runs the host's settings screen (data\menu\options.png, tabs, scrolling list,
# help strip, SAVE / LOAD / QUIT / DONE) and returns what loc_4BAA4 returned (-1 done, 100 save,
# 101 load); the pointer is shown again as before the old loop, and loc_4B788's own epilogue
# follows (the save and load lists, pointer range back). The old drawing and loop stay in the
# listing, not reached.
#
# QUIT: the hook sets "abort this day" (loc_92E74, as loc_11DC0 does), so the tactical loop ends
# through its normal exit (loc_10BB6 -> loc_11358) and the day loop reads OFFICE.SAV (loc_4FD04).
# There HookOptionsQuitCheck takes the path of the office door instead (loc_4FD2E): back to the
# main menu.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookOptionsScreen')) { throw 'Options screen patch: already applied.' }

function Swap([string]$what, [string]$needle, [string]$replacement) {
    $found = [regex]::Matches($script:source, [regex]::Escape($needle)).Count
    if ($found -ne 1) { throw "Options screen patch: '$what' expected 1 match, found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

# These dialogs accept the pointer across the screen. Drop their move into the
# popup and the matching position restore. Native pointer range changes and
# the input loops for the dialog buttons stay in place.
function Remove-DialogPointerBlock([string]$start, [string]$end, [string]$call) {
    $from = $script:source.IndexOf($start + "`n")
    if ($from -lt 0) { throw "Dialog pointer block '$start' not found." }
    $to = $script:source.IndexOf($end + "`n", $from)
    if ($to -le $from -or
        !$script:source.Substring($from, $to - $from).Contains("call $call`n")) {
        throw "Dialog pointer block '$start' through '$end' not found."
    }
    $script:source = $script:source.Remove($from + $start.Length + 1, $to - $from - $start.Length - 1)
}

Swap 'interactive dialogue pointer save' "test ch, ch`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_260CF`nACTION_CALL`ncall loc_67E18`nloc_260CF:`n" "loc_260CF:`n"
Remove-DialogPointerBlock 'loc_260CF:' 'loc_2610F:' 'loc_681D0'
Remove-DialogPointerBlock 'loc_26B9B:' 'loc_26BD4:' 'loc_67E30'
Remove-DialogPointerBlock "call loc_27494`nACTION_CALL`ncall loc_67E18" 'loc_27682:' 'loc_681D0'
Swap 'question pointer save' "call loc_27494`nACTION_CALL`ncall loc_67E18`nloc_27682:`n" "call loc_27494`nloc_27682:`n"
Remove-DialogPointerBlock 'loc_27854:' 'loc_27860:' 'loc_67E30'
Remove-DialogPointerBlock 'loc_279B1:' 'loc_279ED:' 'loc_681D0'
Remove-DialogPointerBlock 'loc_27AF0:' 'loc_27AFC:' 'loc_67E30'
Swap 'portrait dialogue pointer save' "call loc_67BF0`ntest bl, bl`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_28D88`nACTION_CALL`ncall loc_67E18`nloc_28D88:`n" "call loc_67BF0`nloc_28D88:`n"
Remove-DialogPointerBlock 'loc_28D88:' 'loc_28DC8:' 'loc_681D0'
Remove-DialogPointerBlock "jz loc_28F92" 'loc_28F7E:' 'loc_67E30'
Swap 'pay dialogue pointer save' "test dl, dl`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_29131`nACTION_CALL`ncall loc_67E18`nloc_29131:`n" "loc_29131:`n"
Swap 'pay dialogue background setup' "loc_29131:`nACTION_CALL`ncall loc_46B1C`n" "ACTION_CALL`ncall loc_46B1C`nloc_29131:`n"
Remove-DialogPointerBlock 'loc_29131:' 'loc_2916D:' 'loc_681D0'
Swap 'pay dialogue pointer restore' "call loc_67E30`nmov eax, [loc_229D00]`nmov [loc_229CF0], eax`nmov eax, [loc_229D04]`nmov [loc_229CEC], eax`nloc_29413:`n" "mov eax, [loc_229D00]`nmov [loc_229CF0], eax`nmov eax, [loc_229D04]`nmov [loc_229CEC], eax`nloc_29413:`n"

Swap 'screen' "call loc_682AC`nmov ebx, 0x19`nxor esi, esi`nmov [esp+0x8], ebx`n" `
    "call loc_682AC`nHOST_HOOK HookOptionsScreen`npush eax`nACTION_CALL`ncall loc_673AC`npop eax`njmp opt_screen_done`nmov ebx, 0x19`nxor esi, esi`nmov [esp+0x8], ebx`n"
Swap 'result' "call loc_4BAA4`nmov bh, [loc_92DE2]`n" "call loc_4BAA4`nopt_screen_done:`nmov bh, [loc_92DE2]`n"
Swap 'tactical quit button' "call loc_1CB78`ncmp edx, 0x64`n" `
    "call loc_1CB78`ncmp edx, 102`njb opt_screen_save_load`nHOST_HOOK HookOptionsQuit`njmp loc_4BA99`nopt_screen_save_load:`ncmp edx, 0x64`n"
Swap 'quit' "mov eax, loc_90E3C`nACTION_CALL`ncall loc_4E964`nmov byte [loc_92E4F], 0x1`ncmp byte [esp], 0x0`n" `
    "mov eax, loc_90E3C`nACTION_CALL`ncall loc_4E964`nmov byte [loc_92E4F], 0x1`nHOST_HOOK HookOptionsQuitCheck`njnz near loc_4FD2E`ncmp byte [esp], 0x0`n"

# Fade speed (settings.json "fadeSpeed", host-mods-options.c): every screen fade goes through loc_52908.
Swap 'fade' "loc_52908:`npush esi`npush edi`npush ebp`nsub esp, 0x810`n" "loc_52908:`nHOST_HOOK HookFadeSpeed`npush esi`npush edi`npush ebp`nsub esp, 0x810`n"

# The top panel's whoosh ends with its flip animation when the fades are faster (HookPanelSound,
# HookPanelSoundEnd in host-mods-options.c). The sound starts: the opening and switching flips go
# through stash_transition_sound (patch-sector-stash.ps1), the closing one calls loc_5CB34 itself.
Swap 'panel sound' "stash_transition_sound:`ncmp byte [_guest_stash_active], 0`nje loc_5CB34`nHOST_HOOK HookStashTransitionSound`nret`n" `
    "stash_transition_sound:`ncmp byte [_guest_stash_active], 0`njne panel_sound_stash`ncall loc_5CB34`nHOST_HOOK HookPanelSound`nret`npanel_sound_stash:`nHOST_HOOK HookStashTransitionSound`nHOST_HOOK HookPanelSound`nret`n"
Swap 'closing sound' "mov ebp, loc_22A3FC`nACTION_CALL`ncall loc_5CB34`nloc_4A34D:`n" "mov ebp, loc_22A3FC`nACTION_CALL`ncall loc_5CB34`nHOST_HOOK HookPanelSound`nloc_4A34D:`n"
# The ends of the three animations.
Swap 'opening end' "jge near loc_47C08`nxor eax, eax`nACTION_CALL`ncall loc_67478`n" "jge near loc_47C08`nxor eax, eax`nACTION_CALL`ncall loc_67478`nHOST_HOOK HookPanelSoundEnd`n"
Swap 'closing end' "jnz loc_4A34D`nACTION_CALL`ncall loc_67BF0`n" "jnz loc_4A34D`nHOST_HOOK HookPanelSoundClose`nACTION_CALL`ncall loc_67BF0`n"
Swap 'switching end' "loc_513A4:`nmov eax, loc_22A3FC`nACTION_CALL`ncall loc_47020`n" "loc_513A4:`nmov eax, loc_22A3FC`nACTION_CALL`ncall loc_47020`nHOST_HOOK HookPanelSoundEnd`n"

# The door and lock videos (settings.json "doorVideos", host-mods-options.c): a click ends a clip
# (and the second one), the setting off skips both.
$play = "xor ecx, ecx`npush 0x1`nmov ebx, [esp+0x44]`nmov edx, [esp+0x3c]`nlea eax, [esp+0x24]`nACTION_CALL`ncall loc_5BFF8`n"
Swap 'door video 1' "loc_3B333:`npop edi`nmov eax, 0x2b11`nACTION_CALL`ncall loc_5EDE0`n$($play)mov eax, [esp+0x41]`n" `
    "loc_3B333:`npop edi`nHOST_HOOK HookDoorVideoFirst`njnz door_video_1_done`nmov eax, 0x2b11`nACTION_CALL`ncall loc_5EDE0`n$($play)HOST_HOOK HookDoorVideoDone`ndoor_video_1_done:`nmov eax, [esp+0x41]`n"
Swap 'door video 2' "loc_3B3CF:`nmov ebx, esp`nmov edx, 0x46`nmov eax, 0x2b11`nACTION_CALL`ncall loc_5EDE0`n$($play)loc_3B3F5:`n" `
    "loc_3B3CF:`nHOST_HOOK HookDoorVideoSecond`njnz loc_3B3F5`nmov ebx, esp`nmov edx, 0x46`nmov eax, 0x2b11`nACTION_CALL`ncall loc_5EDE0`n$($play)HOST_HOOK HookDoorVideoDone`nloc_3B3F5:`n"
Swap 'video click' "loc_5BE18:`npush ebx`npush ecx`npush edx`npush esi`npush edi`nmov esi, eax`n" `
    "loc_5BE18:`npush ebx`npush ecx`npush edx`npush esi`npush edi`nmov esi, eax`nHOST_HOOK HookFlicSkip`njz flic_no_click`nxor eax, eax`njmp loc_5BFF2`nflic_no_click:`n"
$source = "extern _HookOptionsScreen`nextern _HookOptionsQuit`nextern _HookOptionsQuitCheck`nextern _HookFadeSpeed`nextern _HookPanelSound`nextern _HookPanelSoundEnd`nextern _HookDoorVideoFirst`nextern _HookDoorVideoSecond`nextern _HookFlicSkip`nextern _HookDoorVideoDone`n" + $source
# Capture the original question panel after JA draws its text and buttons, before the final blit.
Swap 'native confirmation on settings' "add eax, 0x2e74`nACTION_CALL`ncall loc_52AE0`nACTION_CALL`ncall loc_673AC`nACTION_CALL`ncall loc_2538C`nmov ch, al`n" `
    "add eax, 0x2e74`nHOST_HOOK HookOptionsQuestionPanel`nHOST_HOOK HookZoomConfirmationPaint`nACTION_CALL`ncall loc_52AE0`nACTION_CALL`ncall loc_673AC`nACTION_CALL`ncall loc_2538C`nmov ch, al`n"
$source = "extern _HookOptionsQuestionPanel`nextern _HookZoomConfirmationPaint`nextern _HookPanelSoundClose`n" + $source
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
