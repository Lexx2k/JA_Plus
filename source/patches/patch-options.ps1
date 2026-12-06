# Options in settings.json and volume steps (applies after patch-scroll.ps1 and every other patch;
# host part: host-mods-options.c).
#
# Volume. The game keeps a music volume loc_963A0 (0..100, set to 100 or 80 by the sound start-up
# loc_5C1DC) and an effects volume loc_963A8 (70), changed by the keys 0/9 (loc_13D0A / loc_13CE8,
# +-1) and ,/. (loc_13D2E / loc_13D54, +-1), which hand them to the drivers (loc_5CEB4 ->
# AIL_set_XMIDI_master_volume = win_midi_volume -> HostSetMidiVolume, loc_5CE94 ->
# AIL_set_digital_master_volume = win_digital_volume -> HostSetDigitalVolume; scale 0..127).
# Nothing else applies them: until a volume key is pressed both drivers stay at their own full
# volume 127, which is "today's volume". The digital master volume scales every sample: effects
# and speech alike. The option bytes Sound FX (0) and Music (1) only switch: Sound FX off plays no
# sample at all (loc_5CB34, loc_5C9C0, loc_5CC6C test it; speech too), Music off stops the music.
#
# Now: Sound FX and Music show a step 0..10 in place of ON/OFF. Step 0 = the option byte 0 (exactly
# OFF), steps 1..10 = byte 1 and a driver master volume from opt_volume_table (10 = 127 = today's
# volume, 3 dB per step below it). The step is kept in the game's own variables as step * 10
# (loc_963A8 effects, loc_963A0 music; still saved, never loaded, see below). A left click goes one
# step up (10 -> 0), a right click one step down (0 -> 10; also for Scroll Speed). The volume keys
# move one step (no wrap) and apply at once. The office options switch shows on/off of the same
# value; switching on brings back the last step. Voices has its own mixer level and playback gate.
#
# settings.json: the game calls HostOptionsApply after its option defaults (loc_37A0C: start and new
# game) and after the sound start-up (loc_5C4C0), and HostOptionsChanged after every change in
# either options screen or by a volume key. Loading a save no longer takes the options block
# (0x14 bytes at loc_1163B8) and the two volumes from the file: they are read into
# guest_opt_discard; the save format is unchanged (still written). Note: loc_758AD is the game's
# read and loc_75FE3 its write (checked with a write watch on loc_963A0; the header of
# patch-scroll.ps1 has them swapped).
#
# Fast Anims as a step 1..10 (once patch-options2.ps1): option byte loc_1163C1, the frame time at
# loc_1C2F6; described in host-mods-options.c.
#
# Every place is a HOST_HOOK line (source\host\host-hook.h); the logic is in the Hook* functions at
# the end of host-mods-options.c. A decision comes back in ZF; the hooks at the start of
# patch-scroll.ps1's routines scroll_click and scroll_office_click return at once when they handled
# the entry (ZF = 0). What stays here: the load redirect to guest_opt_discard, the skipped "sound
# needs subtitles" test, the music restart test of guest_opt_was_on and the office switch of Fast
# Anims (on for every step but 1, as patch-scroll.ps1 does for Scroll Speed).
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('OPTIONS_SETTINGS_APPLIED')) { throw 'Options patch: already applied.' }
if (!$source.Contains('SCROLL_SPEED_APPLIED')) { throw 'Options patch: patch-scroll.ps1 is not applied.' }

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$count = 1) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $count) { throw "Options patch: '$what' expected $count match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

# settings in, after the game's defaults and after the sound start-up
Swap 'defaults' "mov [loc_1163CB], ah`n" "mov [loc_1163CB], ah`nHOST_HOOK HookOptStartup ; OPTIONS_SETTINGS_APPLIED`n"
Swap 'sound start-up' "loc_5C4C0:`npop ebp`n" "loc_5C4C0:`nHOST_HOOK HookOptStartup`npop ebp`n"
# loading a save keeps the current options and volumes
Swap 'load options' "mov eax, loc_1163B8`nmov ecx, [loc_92F54]`nACTION_CALL`ncall loc_758AD`n" "mov eax, _guest_opt_discard`nmov ecx, [loc_92F54]`nACTION_CALL`ncall loc_758AD`n" 2
Swap 'load music volume' "mov eax, loc_963A0`nmov ecx, [loc_92F54]`nACTION_CALL`ncall loc_758AD`n" "mov eax, _guest_opt_discard`nmov ecx, [loc_92F54]`nACTION_CALL`ncall loc_758AD`n"
Swap 'load effects volume' "mov eax, loc_963A8`nmov ecx, [loc_92F54]`nACTION_CALL`ncall loc_758AD`n" "mov eax, _guest_opt_discard`nmov ecx, [loc_92F54]`nACTION_CALL`ncall loc_758AD`n"
# Start and wait for dedicated speech according to Voices.
foreach ($branch in 'jnz loc_2824E', 'jz near loc_5CA6A', 'jz loc_5CCF0') {
    $voiceCheck = "cmp byte [loc_1163B8], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`n$branch`n"
    Swap "voice toggle ($branch)" $voiceCheck ($voiceCheck.Replace('loc_1163B8', '_guest_voices_enabled'))
}
Swap 'subtitle timing without speech' "mov al, [loc_1163B8]`nxor al, 0x1`n" "mov al, [_guest_voices_enabled]`nxor al, 0x1`n"
# Some voice clips are preloaded into the same bank as effects. Classify them at load time.
Swap 'sound archive' "loc_5C0EC:`npush ebx`n" "loc_5C0EC:`nHOST_HOOK HookAudioSoundArchive`npush ebx`n"
Swap 'preloaded sound' "mov ebx, eax`nmov eax, esi`nmov edi, 0x1`nACTION_CALL`ncall loc_534A4`n" "mov ebx, eax`nHOST_HOOK HookAudioBankCue`nmov eax, esi`nmov edi, 0x1`nACTION_CALL`ncall loc_534A4`n"
Swap 'preloaded sound toggle' "cmp byte [loc_1163B8], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_5CB63`n" "HOST_HOOK HookAudioBankCanPlay`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_5CB63`n"
Swap 'preloaded voice starts' "call loc_788C5`nadd esp, 0x8`nmov edi, [esi*4+loc_32EEB8]`npush edi`n" "call loc_788C5`nadd esp, 0x8`nmov edi, [esi*4+loc_32EEB8]`nHOST_HOOK HookAudioBankVoiceStart`npush edi`n"
# volume keys: one step (eax = +-1, ecx = 0 effects / 1 music)
Swap 'music down' "loc_13CE8:`nmov ebx, [loc_963A0]`n" "loc_13CE8:`nmov eax, -1`nmov ecx, 0x1`nHOST_HOOK HookOptKey`njmp loc_1409B`nmov ebx, [loc_963A0]`n"
Swap 'music up' "loc_13D0A:`nmov eax, [loc_963A0]`n" "loc_13D0A:`nmov eax, 0x1`nmov ecx, 0x1`nHOST_HOOK HookOptKey`njmp loc_1409B`nmov eax, [loc_963A0]`n"
Swap 'effects up' "loc_13D2E:`nmov ecx, [loc_963A8]`n" "loc_13D2E:`nmov eax, 0x1`nxor ecx, ecx`nHOST_HOOK HookOptKey`njmp loc_1409B`nmov ecx, [loc_963A8]`n"
Swap 'effects down' "loc_13D54:`nmov edx, [loc_963A8]`n" "loc_13D54:`nmov eax, -1`nxor ecx, ecx`nHOST_HOOK HookOptKey`njmp loc_1409B`nmov edx, [loc_963A8]`n"
# tactical options screen
Swap 'button state' "loc_4BAC4:`nmov eax, 0x1`nACTION_CALL`ncall loc_678E8`n" "loc_4BAC4:`nmov eax, 0x1`nACTION_CALL`ncall loc_678E8`nHOST_HOOK HookOptButtons`n"
Swap 'right button' "test byte [loc_229CF4], 0x1`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_4BFC5`n" "HOST_HOOK HookOptClickTest`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_4BFC5`n"
Swap 'sound needs subtitles' "cmp byte [loc_1163BD], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_4BB84`nloc_4BB56:`n" "loc_4BB56:`n"
Swap 'tactical subtitle toggle' "loc_4BB56:`nmovsx eax, di`ncmp eax, 0x5`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_4BB70`ncmp byte [loc_1163BD], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_4BB70`ncmp byte [loc_1163B8], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_4BB84`n" "loc_4BB56:`n"
Swap 'click' "scroll_click:`ncmp esi, 0x2`n" "scroll_click:`nHOST_HOOK HookOptClick`njz opt_click_other`nret`nopt_click_other:`ncmp esi, 0x2`n"
Swap 'speed down' "mov ch, [scroll_next+eax]`n" "mov ch, [scroll_next+eax]`nHOST_HOOK HookOptSpeedBack`n"
Swap 'changed' "call scroll_click`nsar edx, 0x10`nmov [esi+loc_1163B8], ch`n" "call scroll_click`nsar edx, 0x10`nmov [esi+loc_1163B8], ch`nHOST_HOOK HookOptChanged`n"
Swap 'music restart' "cmp esi, 0x1`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_4BF91`ncmp word [loc_96360], 0x0`n" "cmp esi, 0x1`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_4BF91`ncmp byte [_guest_opt_was_on], 0x0`njnz loc_4BF91`ncmp word [loc_96360], 0x0`n"
Swap 'step text' "scroll_value_text:`ncmp dword [scroll_entry], 0x2`n" "scroll_value_text:`nHOST_HOOK HookOptValueText`ncmp dword [scroll_entry], 0x2`n"
# office options screen
Swap 'office subtitle toggle' "loc_4D19A:`ntest si, si`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_4D1BB`ncmp byte [loc_1163B8], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_4D1BB`ncmp byte [loc_1163BD], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_4D1BB`nmov eax, 0x5`nACTION_CALL`ncall loc_4CF10`nloc_4D1BB:`nmovsx eax, si`ncmp eax, 0x5`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_4D1CC`ncmp byte [loc_1163B8], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_4D1E3`nloc_4D1CC:`n" "loc_4D19A:`nloc_4D1BB:`nloc_4D1CC:`n"
Swap 'office click' "scroll_office_click:`ncmp esi, 0x2`n" "scroll_office_click:`nHOST_HOOK HookOptOfficeClick`njz opt_office_other`nret`nopt_office_other:`ncmp esi, 0x2`n"
Swap 'office changed' "call scroll_office_click`nmov [esp+0x14], ah`nmov [esi+loc_1163B8], ah`n" "call scroll_office_click`nmov [esp+0x14], ah`nmov [esi+loc_1163B8], ah`nHOST_HOOK HookOptChanged`n"
Swap 'office switch' "loc_4D3EC:`ncmp eax, 0x2`n" "loc_4D3EC:`ncmp eax, 0x9`nje opt_office_anim_shown`ncmp eax, 0x2`n"
# Fast Anims: the frame time of an animation that may be sped up
Swap 'frame time' "cmp byte [eax*8+loc_93165], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_1C329`n" "cmp byte [eax*8+loc_93165], 0x0 ; OPTIONS2_ANIMS_APPLIED`nACTION_CONDITIONAL_JUMP_FORWARD`njz opt_anim_time`n"

# Blood stains in the tactical picture, above ground textures and under the items and soldiers.
# Skip the per-tile hook when the settings.json option is off.
Swap 'draw blood stains' "loc_16AF1:`nxor eax, eax`n" "loc_16AF1:`ncmp byte [_guest_blood_stains], 0`nje opt_blood_draw_done`nHOST_HOOK HookBloodDraw`nopt_blood_draw_done:`nxor eax, eax`n"
Swap 'wound stains' "loc_3955A:`nmov al, [esp+0x8]`nsub [esi+0x183], al`n" "loc_3955A:`nHOST_HOOK HookBloodWound`nmov al, [esp+0x8]`nsub [esi+0x183], al`n"
Swap 'death stains' "loc_3A920:`nmov byte [esi+0x185], 0x0`n" "loc_3A920:`nHOST_HOOK HookBloodDeath`nmov byte [esi+0x185], 0x0`n"
Swap 'age stains with tactical rounds' "mov eax, 0x5`nACTION_CALL`ncall loc_1F724`ntest eax, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_12780`n" "HOST_HOOK HookBloodAge`nmov eax, 0x5`nACTION_CALL`ncall loc_1F724`ntest eax, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_12780`n"
Swap 'new deployment' "loc_2AD20:`npush ebx`n" "loc_2AD20:`nHOST_HOOK HookBloodReset`npush ebx`n"

$hooks = 'HookOptStartup', 'HookOptChanged', 'HookOptKey', 'HookOptButtons', 'HookOptClickTest', 'HookOptClick', 'HookOptSpeedBack',
    'HookOptValueText', 'HookOptOfficeClick', 'HookOptAnimTime', 'HookBloodDraw', 'HookBloodWound', 'HookBloodDeath',
    'HookBloodAge', 'HookBloodReset', 'HookAudioSoundArchive', 'HookAudioBankCue', 'HookAudioBankCanPlay', 'HookAudioBankVoiceStart'
$head = (@($hooks | ForEach-Object { "extern _$_" }) + 'extern _guest_opt_discard' + 'extern _guest_opt_was_on' + 'extern _guest_blood_stains' + 'extern _guest_voices_enabled') -join "`n"
$code = "
; ---- options in settings.json, volume and Fast Anims steps (patch-options.ps1; host-mods-options.c) ----
; scroll_entry (patch-scroll.ps1) for HookOptValueText
global _guest_opt_scroll_entry
_guest_opt_scroll_entry equ scroll_entry
; frame time of a sped-up animation (option byte not 0): eax -> loc_1C33B
opt_anim_time:
HOST_HOOK HookOptAnimTime
jmp loc_1C33B
; office switch of Fast Anims shown: on for every step but 1
opt_office_anim_shown:
cmp byte [loc_1163C1], 0x0
setne dl
movsx si, dl
jmp loc_4D40B
"
$source = $head + "`n`n" + $source.TrimEnd("`n") + "`n" + $code.Replace("`r`n", "`n")
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
