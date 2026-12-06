# Lines and reactions of the "likes" relation from Deadly Games (see host-mods-relvoices.c and
# docs\deadly-games-quirks-and-relations.md). Apply after every other patch, patch-quirks.ps1
# included.  The sites are HOST_HOOK lines (source\host\host-hook.h); the logic is in the Hook* functions
# at the end of host-mods-relvoices.c.  R0 (the hire check) and R3 (the complaint) are part of the hooks
# of patch-quirks.ps1 (HookQuirkHire, HookQuirkComplaint), which share guest_rel_join and
# guest_rel_complain with this file.
#
# A fourth kind of spoken line for the game's line routine loc_24F08 (Deadly Games loc_31768):
# kind 11 "REL", text file EDT\RELQUOTE.EDT (4 records per merc), archive REL\<merc>, entry
# <merc>REL<line>.8. The kinds 0-10 (AIM, DAY, PST, JAC, INV, SIG, QST, BRE, NAT, SAN, INT) keep
# their tables; kind 11 only swaps the text file name and the archive folder.
#   rel 0  A.I.M.: joins because the merc he likes is on the team (DG A.I.M. line 15, loc_2C343)
#   rel 1  field: a teammate he likes died (DG field line 11, loc_4BA5F)
#
#  R0  loc_219CC (hire check, patch-quirks L1): remembers the merc that joins for his friend in
#      guest_rel_join (in HookQuirkHire); loc_22014 (A.I.M. hire, line 10 "joins") then says rel 0 instead, if he
#      has it. (DG: loc_2D674 returns 15, loc_2C343 hires with line 15)
#  R1  loc_3A4A4 (a merc dies; at loc_3A66B, team mercs only): guest_rel_died picks the
#      teammates who like him; each is queued with loc_1B2A4 (= DG loc_21FB8) as line 0x40,
#      which loc_1B324 (= DG loc_22044) speaks as rel 1 through loc_299B8 (= DG loc_37EE8).
#  R2  loc_5097C (dismissal; where it sets profile byte 61 "refuses to return", the merc took
#      offence): guest_rel_fired: who likes him asks 25 % more, a liker on the team complains.
#      (DG loc_589A4 -> loc_58CA4, flag used by loc_88F98 / loc_8864C)
#  R3  loc_44634 (end-of-day complaint, patch-quirks L2): a pending complaint from R2
#      returns 2 (turnover; in HookQuirkComplaint).
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookRelAimLine')) { throw 'Relation voices patch: already applied.' }
if (!$source.Contains('HOST_HOOK HookQuirkHire')) { throw 'Relation voices patch: needs patch-quirks.ps1 first.' }

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $needle = $needle.Replace("`r`n", "`n"); $replacement = $replacement.Replace("`r`n", "`n")
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "Relation voices patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

# ---- kind 11 in loc_24F08: text file name (eax = this kind's name in the copied table) --------
Swap 'kind 11 text file' @'
rep movsd 
add eax, ebx
cmp edx, 0x4
'@ @'
rep movsd 
add eax, ebx
cmp edx, 0xb
jnz rel_text_std
mov eax, _guest_rel_text_name
rel_text_std:
cmp edx, 0x4
'@
# ... and the archive folder, at the two places that take it from the copied table (eax = kind)
Swap 'kind 11 folder 1' @'
lea ebp, [esp+0x90]
lea edx, [eax*4+0x0]
add ebp, edx
cmp eax, 0x8
'@ @'
lea ebp, [esp+0x90]
lea edx, [eax*4+0x0]
add ebp, edx
cmp eax, 0xb
jnz rel_folder1_std
mov ebp, _guest_rel_folder
rel_folder1_std:
cmp eax, 0x8
'@
Swap 'kind 11 folder 2' @'
lea ebp, [esp+0x94]
shl eax, 0x2
add ebp, eax
push ebp
'@ @'
lea ebp, [esp+0x94]
shl eax, 0x2
add ebp, eax
cmp eax, 0x2c
jnz rel_folder2_std
mov ebp, _guest_rel_folder
rel_folder2_std:
push ebp
'@

# ---- R0: loc_22014 (al = merc, ebx = line; stack: text buffer, kind 0, merc, 1): line 10 becomes rel 0.
Swap 'R0 A.I.M. line' @'
push dword loc_2299BC
sub edx, esi
mov al, [loc_22A044]
add edx, edx
ACTION_CALL
call loc_24F08
'@ @'
push dword loc_2299BC
sub edx, esi
mov al, [loc_22A044]
add edx, edx
HOST_HOOK HookRelAimLine
ACTION_CALL
call loc_24F08
'@

# ---- R1: field line routine loc_299B8 (edi = merc; stack: text buffer, kind 1, ...) ------------
Swap 'R1 field line' @'
push dword loc_2299BC
lea edx, [edi+eax]
sar ebx, 0x18
mov eax, edi
ACTION_CALL
call loc_24F08
'@ @'
push dword loc_2299BC
lea edx, [edi+eax]
sar ebx, 0x18
mov eax, edi
HOST_HOOK HookRelFieldLine
ACTION_CALL
call loc_24F08
'@
# queued line 0x40 = rel 1 (esi = soldier; the slot's queue entry is loc_92DEC)
Swap 'R1 queue' @'
loc_1B3B0:
mov al, dl
mov bl, 0x1
'@ @'
loc_1B3B0:
HOST_HOOK HookRelQueue
jz near loc_1B4C7
mov al, dl
mov bl, 0x1
'@
# a team merc died (esi = him): queue rel 1 for every teammate who liked him
Swap 'R1 death' @'
loc_3A66B:
xor edx, edx
mov dl, [loc_22A039]
'@ @'
loc_3A66B:
HOST_HOOK HookRelDied
xor edx, edx
mov dl, [loc_22A039]
'@

# ---- R2: dismissed and took offence (esi = soldier) -----------------------------------------
Swap 'R2 fired' @'
mov [eax+_guest_profiles+0x3d], dh
push 0x1
'@ @'
mov [eax+_guest_profiles+0x3d], dh
HOST_HOOK HookRelFired
push 0x1
'@

# The gun warning runs only in the combat branch of the player's attack click.
Swap 'blocked gun order' @'
jz near loc_1E016
mov dl, 0xffffff9c
mov ebx, [loc_229DEC]
'@ @'
jz near loc_1E016
HOST_HOOK HookWarnBlockedShot
jc near loc_1ECFD
mov dl, 0xffffff9c
mov ebx, [loc_229DEC]
'@
Swap 'cover preview samples' @'
HOST_HOOK HookWpnLofHeight
ACTION_CALL
call loc_53538
lea ebp, [eax+0x1194]
'@ @'
HOST_HOOK HookWpnLofHeight
HOST_HOOK HookWarningLofSample
jc short clear_shot_sampled
ACTION_CALL
call loc_53538
clear_shot_sampled:
lea ebp, [eax+0x1194]
'@
Swap 'keep aim after warning speech' @'
loc_29D3F:
ACTION_CALL
call loc_3F724
loc_29D44:
'@ @'
loc_29D3F:
HOST_HOOK HookKeepShotWarningView
jc short loc_29D44
ACTION_CALL
call loc_3F724
loc_29D44:
'@
Swap 'clear warning when ending a turn' @'
loc_121D8:
'@ @'
loc_121D8:
HOST_HOOK HookClearShotWarning
'@

$hooks = 'HookRelAimLine', 'HookRelFieldLine', 'HookRelQueue', 'HookRelDied', 'HookRelFired', 'HookWarnBlockedShot', 'HookWarningLofSample', 'HookClearShotWarning', 'HookKeepShotWarningView'
$head = (@('extern _guest_rel_text_name', 'extern _guest_rel_folder') + ($hooks | ForEach-Object { "extern _$_" })) -join "`n"
[IO.File]::WriteAllText($Path, $head + "`n`n" + $source, [Text.Encoding]::ASCII)
