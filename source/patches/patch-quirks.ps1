# Merc quirks and relations taken from Deadly Games (see docs\deadly-games-quirks-and-relations.md).
# Applied after all other patches. Every site below is one HOST_HOOK line (source\host\host-hook.h);
# the logic, the data and the log are the Hook* functions of host-mods-quirks.c.
#
# This script holds what patch-quirks.ps1, patch-quirksay.ps1 and the parts of patch-relvoices.ps1
# that changed the code inserted here were before the logic moved to C (the history is in git).
#
# Profile (90 bytes, _guest_profiles + id*0x5A; DG: loc_2D40B8 + id*0x84, file offset - 12):
#   +0x2F quirk = DG +0x4D      +0x3A comes to hate = DG +0x57    +0x3C refuses / hates now = DG +0x58
#   +0x4F likes = DG +0x56 (byte 79, unused by the original game)
# Soldier (0x200 bytes, loc_FA958 + slot*0x200; DG loc_2F8978 table / 0x200 bytes):
#   +0x179 profile id = DG +0x175   +0x17A slot = DG +0x176   +0x182 on the team = DG +0x1A9
#   +0x183 life = DG +0x1AB         +0x19C quirk = DG +0x182  +0x3C item in slot 5 (body armour,
#   12-byte slots) = DG +0x41 (13-byte slots)   +0x18F>>24 level = DG +0x1C9   +0x189>>24 dex = DG +0x1C3
# Calls: loc_50AC0 "merc on the team" = DG loc_58B2C / loc_58C00, loc_299B8 merc speaks a field
#   line = DG loc_37EE8, loc_53538 random = DG loc_5B004.
# Items: DG 53 Leather Vest = our 144 (guest_quirk_vest_item).
#
#  Q9   loc_19A6C movement noise: the noise-avoid value (5 x level + dexterity/2) gets +25 for
#       quirk 9 before the wound and breath reductions.  (DG loc_205CC, "add cl, 0x19")
#  Q10a loc_52150 drop all gear (dismissed, dead): slot 5 is kept for quirk 10. (DG loc_59B9C)
#  Q10b loc_497AB and loc_54317 inventory swap: with quirk 10 and the vest in slot 5, putting
#       something there or taking it off is refused and the merc says his "hands off" line (DAY
#       line 14; DG says its line 38).  (DG loc_55F66 in loc_54764, loc_5BFAE in loc_5B6B4)
#       The line is said the way the inventory says item-use lines, not through the field speech
#       loc_299B8: that redraws the tactical map under the speech box, and on the mission
#       preparation screen (loc_497AB) there is no tactical map: the map drawing loc_169E8 takes
#       the picture routine of each tile from the table loc_A8C48, finds 0 there and calls
#       address 0 (guest fault "execute at 00000000").  Deadly Games also leaves the field speech
#       out on its preparation screen.  (host-mods-quirks.c, quirk_inventory_speech)
#  L1   loc_219CC hire check: a refusal for his record (codes 1-5: success, deaths, turnover,
#       non-payment, bad days) becomes a yes when the merc he likes is alive on the team; the
#       refuse (8) and grudge (6) checks after it still apply.  (DG loc_2D674 code 15)  The merc
#       is remembered for the A.I.M. line "joins for his friend" (patch-relvoices.ps1 R0).
#  L2   loc_44634 complaint: the record complaints (1-4) are skipped while the merc he likes is
#       alive on the team; the pacifist (3) and grudge (5) complaints stay.  (DG loc_8864C)  A
#       complaint pending from a dismissal that offended a friend returns 2 (patch-relvoices R3).
#  L3   loc_56630 gun hit chance and loc_56A78 knife fight: merc against merc, +20 when the target
#       is the merc he refuses / hates now, else -20 when it is the merc he likes. (DG loc_5E880)
#  R1   refuses value 100 = any of Gary (1), Larry (12), Sparky (53) (Leon Roachburn): the four
#       "is X on the team" tests on the refuse / comes-to-hate bytes accept it. (DG loc_58BBC)
#
# Not a hook: ACTION_CALL (a timer checkpoint, source\listing\macros.inc) stays before a hook that
# replaces a call, so the checkpoints of a run do not change.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('HOST_HOOK HookQuirkQuiet')) { throw 'Quirks patch: already applied.' }
if (!$source.Contains('_guest_profiles')) { throw 'Quirks patch: needs patch-roster.ps1 first.' }

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $needle = $needle.Replace("`r`n", "`n"); $replacement = $replacement.Replace("`r`n", "`n")
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "Quirks patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

# ---- Q9: quiet movement (ebp = soldier, ebx = 5 x level + dexterity / 2) ----------------------
Swap 'Q9 quiet' @'
sar eax, 1
add ebx, eax
mov al, [ebp+0x184]
sub al, [ebp+0x183]
sub al, [ebp+0x185]
'@ @'
sar eax, 1
add ebx, eax
HOST_HOOK HookQuirkQuiet
mov al, [ebp+0x184]
sub al, [ebp+0x183]
sub al, [ebp+0x185]
'@

# ---- Q10a: keeps the vest when dropping everything (esi = soldier, ebx = slot being emptied) ----
Swap 'Q10a drop all' @'
loc_52165:
cmp byte [ebx], 0x0
'@ @'
loc_52165:
HOST_HOOK HookQuirkKeepVest
jz near loc_52193
cmp byte [ebx], 0x0
'@

# ---- Q10b: will not take the vest off (two inventory screens) ------------------------------
Swap 'Q10b inventory 1' @'
loc_497AB:
test edi, edi
'@ @'
loc_497AB:
HOST_HOOK HookQuirkVest1
test edi, edi
'@
Swap 'Q10b inventory 2' @'
loc_54317:
cmp dword [esp+0x14], 0x0
'@ @'
loc_54317:
HOST_HOOK HookQuirkVest2
cmp dword [esp+0x14], 0x0
'@

# ---- L1: hiring, the merc he likes is on the team (ebx = profile, cl = merc, [esp] = code) ----
Swap 'L1 hire' @'
loc_21AD0:
cmp byte [esp], 0x0
'@ @'
loc_21AD0:
HOST_HOOK HookQuirkHire
cmp byte [esp], 0x0
'@

# ---- R1: refuses group 100 at the four "is he on the team" tests ------------------------------
Swap 'R1 hire refuse' @'
mov al, [ebx+0x3c]
ACTION_CALL
call loc_50AC0
test al, al
ACTION_CONDITIONAL_JUMP_FORWARD
jz loc_21AE8
'@ @'
mov al, [ebx+0x3c]
ACTION_CALL
HOST_HOOK HookQuirkTeamGroup
test al, al
ACTION_CONDITIONAL_JUMP_FORWARD
jz loc_21AE8
'@
Swap 'R1 daily hated' @'
cmp al, [ebx+0x3c]
ACTION_CONDITIONAL_JUMP_FORWARD
jnz near loc_440C8
ACTION_CALL
call loc_50AC0
'@ @'
cmp al, [ebx+0x3c]
ACTION_CONDITIONAL_JUMP_FORWARD
jnz near loc_440C8
ACTION_CALL
HOST_HOOK HookQuirkTeamGroup
'@
Swap 'R1 daily comes to hate' @'
loc_440AF:
xor eax, eax
mov al, [ebx+0x3c]
cmp eax, 0x63
ACTION_CONDITIONAL_JUMP_FORWARD
jz loc_440C8
ACTION_CALL
call loc_50AC0
'@ @'
loc_440AF:
xor eax, eax
mov al, [ebx+0x3c]
cmp eax, 0x63
ACTION_CONDITIONAL_JUMP_FORWARD
jz loc_440C8
ACTION_CALL
HOST_HOOK HookQuirkTeamGroup
'@
Swap 'R1 wants him gone' @'
mov al, [edi+0x3a]
ACTION_CALL
call loc_50AC0
'@ @'
mov al, [edi+0x3a]
ACTION_CALL
HOST_HOOK HookQuirkTeamGroup
'@

# ---- L2: no record complaint while the merc he likes is on the team (ecx = soldier, ebp = profile)
# ZF: jump over the record complaints; CF: a complaint pending from a dismissal returns 2.
Swap 'L2 complaint' @'
mov ebp, _guest_profiles+0x0
sub eax, edx
add ebp, eax
xor edx, edx
xor eax, eax
ACTION_CALL
call loc_1FDEC
cmp al, [ebp+0x36]
'@ @'
mov ebp, _guest_profiles+0x0
sub eax, edx
add ebp, eax
HOST_HOOK HookQuirkComplaint
jz near loc_446CC
jnc quirks_complain_record
mov al, 0x2
pop ebp
pop edi
pop esi
pop ecx
ret
quirks_complain_record:
xor edx, edx
xor eax, eax
ACTION_CALL
call loc_1FDEC
cmp al, [ebp+0x36]
'@

# ---- L3: hit chance against a merc he hates or likes ------------------------------------------
# Gun: edi = shooter, ebx = target, esi = chance so far.
Swap 'L3 gun' @'
mov ebx, loc_FA958
shl eax, 0x9
add ebx, eax
xor eax, eax
mov al, [ebx+0x1f3]
mov al, [ebx+eax*2+0x1e8]
CROUCHSTATE ebx
mov [esp+0x8], al
'@ @'
mov ebx, loc_FA958
shl eax, 0x9
add ebx, eax
HOST_HOOK HookQuirkGun
xor eax, eax
mov al, [ebx+0x1f3]
mov al, [ebx+eax*2+0x1e8]
CROUCHSTATE ebx
mov [esp+0x8], al
'@
# Knife: ecx = attacker, esi = target, bx = attacker's value.
Swap 'L3 knife' @'
movsx ebx, bx
add ebx, eax
loc_56AFC:
xor eax, eax
mov al, [ecx+0x1b9]
'@ @'
movsx ebx, bx
add ebx, eax
loc_56AFC:
HOST_HOOK HookQuirkKnife
xor eax, eax
mov al, [ecx+0x1b9]
'@

$hooks = 'HookQuirkQuiet', 'HookQuirkKeepVest', 'HookQuirkVest1', 'HookQuirkVest2', 'HookQuirkHire',
    'HookQuirkTeamGroup', 'HookQuirkComplaint', 'HookQuirkGun', 'HookQuirkKnife'
$head = ($hooks | ForEach-Object { "extern _$_" }) -join "`n"
[IO.File]::WriteAllText($Path, $head + "`n`n" + $source, [Text.Encoding]::ASCII)
