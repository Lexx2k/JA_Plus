# Own voices for added mercs (see host-mods-voices.c). Apply after patch-roster.ps1.
#
# The game names a merc's speech archives after the merc number in three routines; patch-roster.ps1
# made two of them use the merc named in profile byte 78 ("speaks as") for added mercs (67-98):
#  - loc_24F08, spoken lines: text record and archive AIM\<n>, DAY\<n>, PST\<n>
#  - loc_24D14, a merc saying another merc's name: archive NAMES\<n>
#  - loc_24E44, battle sounds: archive SNDS\<n> (not redirected so far, so added mercs had none)
# With this patch each of them first asks the host tables what the added merc has itself:
#  - guest_voice_lines (8 bytes per merc and kind AIM, DAY, PST): bit <line> set = this line is
#    the merc's own, so text and archive are taken under its own number; otherwise the line is
#    borrowed from the "speaks as" merc as before
#  - guest_voice_own (a byte per merc): 0x08 = own NAMES archive, 0x10 = own SNDS archive;
#    otherwise the "speaks as" merc's archive, now also for battle sounds
# The host builds the archives and text files in the write folder, where the game's loader looks
# before the disc.
#
# The questions are HookVoiceLine (CF = the line is his own), HookVoiceNames (ZF = he has his own
# NAMES archive) and HookVoiceBattle (host-mods-voices.c, source\host\host-hook.h); the jumps stay.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$what, [string]$needle, [string]$replacement) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne 1) { throw "Voices patch: '$what' expected 1 match, found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

Swap 'HD stream entry' "loc_5C16C:`npush ebx`n" "loc_5C16C:`nHOST_HOOK HookHdSpeechEntry`npush ebx`n"
# Spoken lines. Here ecx = merc (67..98), esi = kind (0 AIM, 1 DAY, 2 PST), ebx = line.
Swap 'own spoken line' "cmp esi, 0x2`nja roster_quote_done`nmovzx esi, byte [esi+roster_quote_lines]`n" @"
cmp esi, 0x2
ja roster_quote_done
; The created merc has no hiring or contract dialogue. Return an empty
; subtitle before the native routine updates the replay log or queues audio.
cmp ecx, 98
jne voices_field_or_roster
cmp byte [_guest_custom_merc_active], 0
je voices_field_or_roster
HOST_HOOK HookCustomMercVoiceLine
jc roster_quote_done
mov eax, [esp+0xc]
test eax, eax
jz voices_no_contract
mov byte [eax], 0
voices_no_contract:
pop esi
pop ecx
xor eax, eax
ret 0x10
voices_field_or_roster:
HOST_HOOK HookVoiceLine
jc roster_quote_done
movzx esi, byte [esi+roster_quote_lines]

"@.Replace("`r`n", "`n")

# Names. eax = the merc who speaks. An added merc with its own archive also skips the test that
# stops everyone from number 64 up.
Swap 'own names' "and eax, 0xff`nROSTERVOICE eax`ncmp eax, 0x40`nACTION_CONDITIONAL_JUMP_FORWARD`njge near loc_24E39`n" "and eax, 0xff`nHOST_HOOK HookVoiceNames`njz voices_names_own`ncmp eax, 0x40`nACTION_CONDITIONAL_JUMP_FORWARD`njge near loc_24E39`nvoices_names_own:`n"

# Battle sounds. eax = the merc whose archive SNDS\<n> is opened.
Swap 'skip absent custom battle bank' "loc_24E44:`npush esi`n" "loc_24E44:`ncmp al, 98`njne voices_battle_start`ncmp byte [_guest_custom_battle_muted], 0`nje voices_battle_start`nxor eax, eax`nret 0x4`nvoices_battle_start:`npush esi`n"
Swap 'own battle sounds' "jz loc_24E6C`nand eax, 0xff`npush eax`npush dword loc_904A0`n" "jz loc_24E6C`nand eax, 0xff`nHOST_HOOK HookVoiceBattle`npush eax`npush dword loc_904A0`n"

# Both an in-sector restore and continuing from the menu enter loc_2C898.
# Rebuild the tactical sounds after a successful restore, when the saved team
# and its custom voice have been read. The cancelled restore jumps past here.
Swap 'move continue-game sound reload' "call loc_2C898`nmov eax, 0x2d`nACTION_CALL`ncall loc_31B44`n" "call loc_2C898`n"
Swap 'reload restored tactical sounds' "xor cl, cl`nmov [loc_92DE1], cl`nmov eax, [loc_9635C]`n" "mov eax, 0x2d`nACTION_CALL`ncall loc_31B44`nxor cl, cl`nmov [loc_92DE1], cl`nmov eax, [loc_9635C]`n"
Swap 'reset squad banks before packing' "loc_31AF8:`npush ebx`n" "loc_31AF8:`nHOST_HOOK HookVoiceResetSquadBanks`npush ebx`n"

$head = "extern _HookHdSpeechEntry`nextern _guest_custom_battle_muted`nextern _HookVoiceResetSquadBanks`nextern _HookVoiceLine`nextern _HookVoiceNames`nextern _HookVoiceBattle`nextern _HookCustomMercVoiceLine`n`n"
[IO.File]::WriteAllText($Path, $head + $source, [Text.Encoding]::ASCII)
