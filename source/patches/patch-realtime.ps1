# Real time until contact (host part: host-mods-realtime.c; settings.json "realTimeUntilContact",
# default 1; with 0 every site below runs the original instructions).  Apply after all other
# patches.  It shares no snippet with the bullet patches.  Steps 2 (back to real time after quiet
# turns, "realTimeQuietTurns") and 3 (the D key asks for turns), once patch-realtime2.ps1 and
# patch-realtime3.ps1, are part of it; their description is in host-mods-realtime.c.
#
# Every site is one HOST_HOOK line (source\host\host-hook.h); the logic is in the Hook* functions of
# host-mods-realtime.c, a decision comes back in ZF to the jump after the hook line.
#
# WHAT THE GAME DOES.  loc_92DCB is the turn-based flag.  The tactical main loop (loc_107BC, one
# pass per frame) sets it at loc_1095A whenever the sector holds enemies (loc_22979D + 9 * sector,
# count of enemies) and mercs (loc_22979E + 9 * sector, count of mercs) - no sighting is involved -
# through the "start" steps loc_11D40(0), flag = 1, loc_126C8(0) = begin the player's turn,
# loc_2F928 = redraw the bar, loc_92DCA = 1 (DONE usable).  When the enemy count reaches 0 it clears
# the flag at loc_10A01: flag = 0, loc_229D1C = 20000, loc_92DCA = 0, loc_106F4 (everyone's turn
# state reset, a merc selected).  The sector number box top left blinks while the enemy count is
# not 0 (loc_33768) and the music is chosen from the enemy count too (loc_10B57, loc_3174A): both
# are independent of the flag, so they stay as in combat without any change.
#
# While the flag is 0 the game still has rounds: every 20 s (loc_229D1C, counted down by the timer
# at loc_5F065) the main loop calls loc_126C8 (loc_10A40), which advances the day clock by five
# minutes (loc_1F724), counts the fuses (loc_22A491) and the other per-turn things down, gives
# everyone of slots 0-39 his action points and upkeep (loc_11FB4; mercs also look around,
# loc_1491C) and lets the sector guards (slots 8-15) decide one action each with the ordinary AI
# routine loc_6D1A8 (loop at loc_12878).  The per-frame soldier update (loc_10C78) moves a soldier
# with loc_1B9D4 when he is the one whose turn it is (loc_284F11) or, while the flag is 0, when
# his slot is below 16; everyone else only gets loc_1B694.  That is how mercs and guards move at
# the same time outside combat.  While enemies are in the sector the original stops the round
# clock (loc_109F2 writes -1 into loc_229D1C every pass), because it is in turn-based mode then.
#
# Sighting.  loc_72F50 (viewer, target) is the game's sight test between a man of slots 0-39 and an
# enemy (slots 40-47): direction (14 tiles ahead, 12 at 45 degrees, 8 to the side, 3 and 0 behind:
# table loc_92FC3; 14 all round for someone already known), then the line of sight (loc_58760); on
# success it calls loc_732FC, which enters "sees now" (1) in the viewer's opponent list (soldier +
# 0x13A) and counts his seen opponents (soldier + 0x1D5).  It runs for the mover and against the
# mover on every tile reached (loc_1BC8A: an enemy looks, then slots 0-15 look at him; loc_1BD0F:
# a merc looks, then the enemies look at him), after a turn on the spot (loc_724E0) and at the
# start of a man's turn or round; the flag plays no part.  The AI's alert level (soldier + 0xBB:
# 0 green, 1 yellow, 2 red, 3 black) is set by loc_6D574 from the seen counter, the sector alarm
# loc_22A0CE, "under fire" (+0x1C4) and heard noise; red never falls back to green.  Noise
# (loc_727D0) reaches the native hearing checks in real time. Hearing alone
# keeps the enemy on the investigation path without starting turns.
#
# WHAT THIS PATCH CHANGES (all only with the switch on):
#  1. Start of turns (loc_1095A): the start steps run only when there is contact: someone of slots
#     0-15 sees a living enemy, an enemy sees someone of slots 0-39, or a living enemy is alerted
#     (alert not green, under fire, or the sector alarm is on) - HostRtState reads exactly the
#     opponent lists and alert bytes named above.  Until then the flag stays 0, the pass goes on at
#     loc_10A40 (the game's own real-time branch) and the round clock keeps running.  A start waits
#     while a bullet or a thrown thing is in the air.  At the start every walking man is stopped
#     (loc_196F8) and pending interrupts are dropped.  Sector 1 (index 0, Santino's base) always
#     counts as contact: its escape sequence (loc_22A1F2, loc_12B47) is counted in turns.
#  2. Who saw first (loc_73198, the success branch of loc_72F50): the first sighting while the flag
#     is 0 is noted.  If an enemy was the viewer, the player's turn the start steps have just begun
#     is ended with the game's own end-of-turn routine (loc_121D8, what DONE calls), so the enemies
#     move first.  Otherwise the player's turn stands.
#  3. Back to real time (loc_10EE9, where the main loop begins the player's next turn after the
#     enemies' turn): when there is no contact in the sense of 1, the steps of loc_10A01 run
#     instead (flag = 0, loc_229D1C = 20000, loc_92DCA = 0, loc_106F4).  The same check runs once
#     in the first pass after a save was loaded (loc_2D7F4 sets a mark, loc_1095A looks at it), if
#     the save was made in the player's turn.
#  4. Enemies in real time, by the guards' mechanism: while the sector holds enemies, the 20 s
#     round (loc_1286E) also gives every enemy his action points and upkeep (loc_11FB4), lets him
#     look around (loc_73578) and decide with loc_6D1A8, as at the start of his turn, and ages
#     what both sides know of each other by one turn (loc_740FC, which loc_11FB4 leaves out
#     without turns); the per-frame update (loc_10CE9) moves enemies while the flag is 0; an enemy
#     whose action has ended decides again (loc_1BDED, loc_1C227) until he has nothing to do or
#     no points left, as in his turn.  The guards' "nine times out of ten do nothing in real
#     time" rule of the green routine (loc_6DB47) is not applied to enemies, so their decisions
#     are those of their turns.
#  5. The interrupt routines loc_73D28, loc_73F3C, loc_73AB4, loc_73C00 do nothing while the flag
#     is 0 (they hand the turn over, which has no meaning without turns).
#  6. Time compression (key C, loc_13D8B) is refused while the sector holds enemies, with the
#     game's own "Can't compress time, there are enemies nearby!" (it would run the enemies' rounds
#     a hundred times faster).
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $needle = $needle.Replace("`r`n", "`n"); $replacement = $replacement.Replace("`r`n", "`n")
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "Realtime patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

if ($source.Contains("HOST_HOOK HookRtPass")) { throw 'Realtime patch: already applied.' }

# 1. Start of turns only on contact; 2. the enemies first when one of them saw first.
Swap 'start condition' "cmp byte [eax+loc_22979E], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_109DA`nxor eax, eax`nACTION_CALL`ncall loc_11D40`nmov byte [loc_92DCB], 0x1`n" `
    "cmp byte [eax+loc_22979E], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_109DA`nHOST_HOOK HookRtWant`njz near loc_10A40`nxor eax, eax`nACTION_CALL`ncall loc_11D40`nmov byte [loc_92DCB], 0x1`n"
Swap 'start done' "call loc_2F928`nmov byte [loc_92DCA], 0x1`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_109F2`n" `
    "call loc_2F928`nmov byte [loc_92DCA], 0x1`nHOST_HOOK HookRtStarted`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_109F2`n"
Swap 'sighting' "loc_73198:`ncmp byte [esp+0x4], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_731A8`nmov edx, edi`nmov eax, esi`n" `
    "loc_73198:`ncmp byte [esp+0x4], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_731A8`nHOST_HOOK HookRtSight`nmov edx, edi`nmov eax, esi`n"
Swap 'time compression' "loc_13D8B:`ncmp byte [loc_92DCB], 0x0`n" "loc_13D8B:`nHOST_HOOK HookRtHostile`njnz near loc_13DAD`ncmp byte [loc_92DCB], 0x0`n"
# loc_106F4 is the shared combat reset, used for both victory and loss of contact.
# During an enemy turn loc_284F11 follows the acting soldier. loc_92DC7 holds
# the player's selection from the handoff. Reuse it if that merc can still act.
Swap 'restore player selection at combat end' "jl loc_1076E`nACTION_CALL`ncall loc_2AC60" @"
jl loc_1076E
movzx eax, byte [loc_92DC7]
cmp eax, 8
jae rt_select_available
mov edx, [eax*4+loc_100958]
cmp byte [edx+0x182], 0
je rt_select_available
cmp byte [edx+0x138], 0
je rt_select_available
cmp byte [edx+0x183], 15
jl rt_select_available
jmp rt_store_selection
rt_select_available:
ACTION_CALL
call loc_2AC60
rt_store_selection:
"@
Swap 'stand player mercs after combat' "loc_10784:`nxor dl, dl`nmov [loc_92DDC], dl`nmov [loc_92DCE], dl`nmov edx, 0x1`nmov eax, edx`nACTION_CALL`ncall loc_2F928`npop edx" `
    "loc_10784:`nxor dl, dl`nmov [loc_92DDC], dl`nmov [loc_92DCE], dl`nmov edx, 0x1`nmov eax, edx`nACTION_CALL`ncall loc_2F928`nHOST_HOOK HookRtStandMercs`npop edx"
# The map renderer at loc_172B7 draws the soldier indexed by loc_229CB4.
Swap 'first contact marker' "loc_1293E:`nxor eax, eax`nmov al, [loc_92DC7]`n" "loc_1293E:`nxor eax, eax`nmov al, [loc_92DC7]`nHOST_HOOK HookRtSpotterPing`n"
# 3. Back to real time at the turn boundary (no contact, or quiet turns).
Swap 'turn boundary' "loc_10EE9:`ncmp byte [loc_92DCB], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_10EFC`nmov eax, edi`nACTION_CALL`ncall loc_126C8`nadd [ebp-0x4], al`n" `
    "loc_10EE9:`nHOST_HOOK HookRtBoundary`ncmp byte [loc_92DCB], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_10EFC`nmov eax, edi`nACTION_CALL`ncall loc_126C8`nadd [ebp-0x4], al`nHOST_HOOK HookRtTurnPreview`n"
Swap 'loaded' "loc_2D7F4:`nACTION_CALL`ncall loc_67BF0`nxor eax, eax`nmov al, [loc_92DDF]`n" "loc_2D7F4:`nHOST_HOOK HookRtLoaded`nACTION_CALL`ncall loc_67BF0`nxor eax, eax`nmov al, [loc_92DDF]`n"
Swap 'every pass' "loc_1095A:`nxor eax, eax`nmov al, [loc_22A039]`n" "loc_1095A:`nHOST_HOOK HookRtPass`nxor eax, eax`nmov al, [loc_22A039]`n"
# 4. Enemies in real time.
Swap 'round' "loc_1286E:`nmov ebx, 0x20`nmov edx, 0x1000`n" "loc_1286E:`nHOST_HOOK HookRtRound`nmov ebx, 0x20`nmov edx, 0x1000`n"
Swap 'update' "loc_10CE9:`ncmp ecx, 0x10`n" "loc_10CE9:`nHOST_HOOK HookRtDrive`njnz near loc_10CF7`ncmp ecx, 0x10`n"
Swap 'decide again 1' "loc_1BDED:`nmov al, [esi+0x17a]`ncmp al, [loc_284F11]`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_1BE02`n" `
    "loc_1BDED:`nmov al, [esi+0x17a]`ncmp al, [loc_284F11]`nACTION_CONDITIONAL_JUMP_FORWARD`njz rt_again_1`nHOST_HOOK HookRtAgain`njz near loc_1BE02`nrt_again_1:`n"
Swap 'decide again 2' "loc_1C227:`nmov bh, [loc_284F11]`ncmp bh, [esi+0x17a]`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_1C23C`n" `
    "loc_1C227:`nmov bh, [loc_284F11]`ncmp bh, [esi+0x17a]`nACTION_CONDITIONAL_JUMP_FORWARD`njz rt_again_2`nHOST_HOOK HookRtAgain`njz near loc_1C23C`nrt_again_2:`n"
Swap 'green rule' "loc_6DB47:`nmov dl, al`ncmp byte [loc_92DCB], 0x0`n" "loc_6DB47:`nmov dl, al`nHOST_HOOK HookRtGreen`njnz near loc_6DB86`ncmp byte [loc_92DCB], 0x0`n"
# 5. No interrupts without turns.
Swap 'interrupt by a merc' "loc_73D28:`npush ebx`npush ecx`npush esi`npush edi`nsub esp, 0x4`n" `
    "loc_73D28:`nHOST_HOOK HookRtNoTurns`njz rt_int_1`nmov byte [eax+0x1c1], 0x1`nxor al, al`nret`nrt_int_1:`npush ebx`npush ecx`npush esi`npush edi`nsub esp, 0x4`n"
Swap 'interrupt by an enemy' "loc_73F3C:`npush ebx`npush ecx`npush esi`npush edi`nsub esp, 0x8`n" `
    "loc_73F3C:`nHOST_HOOK HookRtNoTurns`njz rt_int_2`nmov byte [eax+0x1c1], 0x1`nxor al, al`nret`nrt_int_2:`npush ebx`npush ecx`npush esi`npush edi`nsub esp, 0x8`n"
Swap 'interrupt 3' "loc_73AB4:`npush ecx`npush esi`nmov ecx, eax`n" "loc_73AB4:`nHOST_HOOK HookRtNoTurns`njz rt_int_3`nret`nrt_int_3:`npush ecx`npush esi`nmov ecx, eax`n"
Swap 'interrupt 4' "loc_73C00:`npush ebx`npush edx`nmov ebx, [eax+0xb7]`n" "loc_73C00:`nHOST_HOOK HookRtNoTurns`njz rt_int_4`nret`nrt_int_4:`npush ebx`npush edx`nmov ebx, [eax+0xb7]`n"
# Step 3: the D key (key table loc_13328, entry 68 -> loc_13DBC) asks for turns without turns.
Swap 'D key' "loc_13DBC:`nACTION_CALL`ncall loc_53660`ncmp byte [loc_92DCB], 0x0`n" "loc_13DBC:`nACTION_CALL`ncall loc_53660`nHOST_HOOK HookRtAsk`ncmp byte [loc_92DCB], 0x0`n"
Swap 'real-time hearing' "mov [esp+0x14], ah`ntest dh, dh`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_72A57" `
    "mov [esp+0x14], ah`nHOST_HOOK HookRtNoiseGate`njz near loc_72A57"
# The recorded owner still determines whom an explosion can alert. As in DG,
# an explosion persists after that owner dies.
Swap 'explosion outlives its owner' "jge loc_7281B`nshl eax, 0x9`ncmp byte [eax+loc_FAADB], 0x0" `
    "jge loc_7281B`ncmp byte [esp+0x2c], 0x6`nje loc_7281B`nshl eax, 0x9`ncmp byte [eax+loc_FAADB], 0x0"
Swap 'heard known source' "loc_72D60:`nxor eax, eax" "loc_72D60:`nHOST_HOOK HookRtNoiseHeard`nxor eax, eax"
Swap 'heard unknown source' "loc_72EE7:`nmov byte [esi+0x1c1], 0x1" "loc_72EE7:`nHOST_HOOK HookRtNoiseHeard`nmov byte [esi+0x1c1], 0x1"
Swap 'known sound alert' "loc_72D77:`ncmp byte [esp+0x20], 0x0" "loc_72D77:`nHOST_HOOK HookRtNoiseSuspicion`njz loc_72D9A`ncmp byte [esp+0x20], 0x0"
Swap 'explosion alert' "loc_72E6E:`nxor eax, eax" "loc_72E6E:`nHOST_HOOK HookRtNoiseSuspicion`njz loc_72E9C`nxor eax, eax"
Swap 'unlocated alert' "loc_72EF0:`nmov eax, [esi+0xb8]" "loc_72EF0:`nHOST_HOOK HookRtNoiseSuspicion`njz loc_72EB5`nmov eax, [esi+0xb8]"

# Do not move a pending player pickup onto the cursor after the enemy turn starts.
Swap 'pickup during enemy turn' "loc_3C16C:`npush ecx`npush esi" `
    "loc_3C16C:`nHOST_HOOK HookRtPickup`njnz rt_pickup_allowed`nret`nrt_pickup_allowed:`npush ecx`npush esi"

$hooks = 'HookRtWant', 'HookRtStarted', 'HookRtSpotterPing', 'HookRtSight', 'HookRtHostile', 'HookRtStandMercs', 'HookRtBoundary', 'HookRtTurnPreview', 'HookRtLoaded', 'HookRtPass',
    'HookRtRound', 'HookRtDrive', 'HookRtAgain', 'HookRtGreen', 'HookRtNoTurns', 'HookRtAsk',
    'HookRtNoiseGate', 'HookRtNoiseSuspicion', 'HookRtNoiseHeard', 'HookRtPickup'
$head = ($hooks | ForEach-Object { "extern _$_" }) -join "`n"
[IO.File]::WriteAllText($Path, $head + "`n`n" + $source, [Text.Encoding]::ASCII)
