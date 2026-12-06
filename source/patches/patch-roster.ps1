# Gives the game room for mercs beyond the original 60 (numbers 67 to 98).
#
# Numbers 60-66 are natives, Jack, Brenda and Santino and 99-101 are special values, so added
# mercs use 67-98. What this changes (see docs\engine-expansion-survey.md):
#  - the profile array (64 x 0x5A at loc_EBB40) and two per-merc side tables move to larger
#    arrays defined in host-mods.c; the loader reads 99 records from NEWPROF.EDT
#  - the "is this a merc" tests (number below 60, or below 64) also accept 67-98 (ROSTERCMP)
#  - the A.I.M. previous/next buttons run through 97 and skip 60-66; 98 is the custom merc
#  - an added merc speaks and animates as the merc named in profile byte 78 (ROSTERVOICE),
#    because it has no speech archives of its own
#  - small faces of added mercs come from a second sheet loaded by the host (ja-faces.bin)
#  - the entry table of the picture archive (MAIN.DAT) grows from 160 to 256 places, so the
#    archive can hold the added portraits (entries named 67, 68, ...)
# The individual replacements are in patch-roster.json (text snippets, each must match once).
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

foreach ($entry in (Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'patch-roster.json') | ConvertFrom-Json)) {
    $needle = $entry.needle.Replace("`r`n", "`n")
    $first = $source.IndexOf($needle, [StringComparison]::Ordinal)
    if ($first -lt 0 -or $source.IndexOf($needle, $first + 1, [StringComparison]::Ordinal) -ge 0) {
        throw "Roster patch: '$($entry.what)' must match exactly once."
    }
    $source = $source.Remove($first, $needle.Length).Insert($first, $entry.replacement.Replace("`r`n", "`n"))
}

# A.I.M. stored its current profile in the last byte of a packed word.
# Zero-extend it when the whole word was loaded to get that byte.
$unsignedAimId = '(mov ([a-z]{3}), \[loc_22A041\]\n(?:[^\n]+\n){0,2})sar \2, 0x18\n'
$unsignedCount = [regex]::Matches($source, $unsignedAimId).Count
if ($unsignedCount -ne 23) { throw "Roster patch: expected 23 packed A.I.M. ID reads, found $unsignedCount." }
$source = [regex]::Replace($source, $unsignedAimId, '$1shr $2, 0x18' + "`n")

# The interview history was a 60-byte local array. Leave the other locals at
# their original offsets and move those flags into a byte-indexed host table.
$interviewStart = "mov [esp+0x68], eax`nmov ecx, 0xf`nmov edi, esp`nmov esi, loc_1FDB0`n"
$interviewRead = "cmp byte [esp+eax], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_20398"
$interviewSet = "loc_207E2:`nmov eax, [esp+0x81]`nsar eax, 0x18`ninc byte [esp+eax]"
foreach ($needle in @($interviewStart, $interviewRead, $interviewSet)) {
    if ([regex]::Matches($source, [regex]::Escape($needle)).Count -ne 1) { throw "Roster patch: missing unique interview record site" }
}
$source = $source.Replace($interviewStart, "HOST_HOOK HookRosterInterviewReset`n" + $interviewStart)
$source = $source.Replace($interviewRead, $interviewRead.Replace('[esp+eax]', '[_guest_roster_interviews+eax]'))
$source = $source.Replace($interviewSet, $interviewSet.Replace('sar eax', 'shr eax').Replace('[esp+eax]', '[_guest_roster_interviews+eax]'))

# Labels inside the old profile array become offsets into the new one.
$moved = 0
$source = [regex]::Replace($source, 'loc_(E[BCD][0-9A-F]{3})\b', {
    param($m)
    $address = [Convert]::ToInt32($m.Groups[1].Value, 16)
    if ($address -lt 0xEBB40 -or $address -ge 0xED1C0) { return $m.Value }
    $script:moved++
    return ('_guest_profiles+0x{0:x}' -f ($address - 0xEBB40))
})
if ($moved -lt 80) { throw "Roster patch: expected about 87 profile array references, found $moved." }
foreach ($pair in @(@('loc_955ED', '_guest_merc_bytes', 1), @('loc_10DD10', '_guest_merc_flags', 4), @('loc_10AD58', '_guest_main_dir', 58))) {
    $found = ([regex]::Matches($source, $pair[0] + '\b')).Count
    if ($found -ne $pair[2]) { throw "Roster patch: expected $($pair[2]) references to $($pair[0]), found $found." }
    $source = [regex]::Replace($source, $pair[0] + '\b', $pair[1])
}

$head = @"
extern _guest_profiles
extern _guest_merc_bytes
extern _guest_merc_flags
extern _guest_extra_faces
extern _guest_face_sheet
extern _guest_face_id
extern _guest_main_dir
extern _HookRosterDefaults
extern _HookRosterDailyAvailability
extern _HookRosterInterviewReset
extern _guest_roster_interviews
extern _HookCustomMercSmallPortrait
extern _HookCustomMercFaceByte
extern _HookCustomMercPortraitEntry
%macro ROSTERID 2
cmp %1, 0x43
jb %2
cmp %1, 0x62
jbe %%done
cmp %1, 0x66
jb %2
cmp %1, 0xfe
ja %2
%%done:
%endmacro
%macro ROSTERCMP 2
ROSTERID %1, %%plain
cmp %1, 0x7fffffff
jmp %%done
%%plain:
cmp %1, %2
%%done:
%endmacro
%macro ROSTERVOICE 1
ROSTERID %1, %%done
imul %1, %1, 0x5a
movzx %1, byte [%1+_guest_profiles+0x4e]
%%done:
%endmacro

"@
$tail = "roster_quote_lines:`ndb 14`ndb 33`ndb 15`n"
[IO.File]::WriteAllText($Path, $head.Replace("`r`n", "`n") + $source + $tail, [Text.Encoding]::ASCII)
