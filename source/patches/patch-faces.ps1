# Own face animation for added mercs (see host-mods-faces.c). Apply after patch-roster.ps1 (and
# after the other patches; it only touches the face-animation loads).
#
# Two routines load a merc's face animation MORF<n>.PCC from DAT\MF1.DAT (n < 30) or DAT\MF2.DAT:
#  - loc_3A4A4, a merc dies (after loc_3A531): archive by merc number, then the entry "morf%d.pcc"
#  - loc_65FB0: the same with the merc number in esi
# patch-roster.ps1 turned an added merc (67-98) into the merc named in profile byte 78
# (ROSTERVOICE) at both places. With this patch an added merc whose guest_face_own byte is set
# keeps its own number and the archive is the one named in guest_face_archive (built by the host
# in the write folder); otherwise everything stays as patch-roster.ps1 left it.
# (The third ROSTERVOICE outside the quote code, after loc_38304, reads the merc's byte in
# dat\JAGGED.DAT for the small face and is not touched.)
#
# The test "has this merc an own animation" is HookFaceOwnEax / HookFaceOwnEsi (host-mods-faces.c,
# source\host\host-hook.h): ZF = 1 when he has; the jump to the own-archive code stays in the listing.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$what, [string]$needle, [string]$replacement) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne 1) { throw "Faces patch: '$what' expected 1 match, found $found." }
    $script:source = $script:source.Replace($needle, $replacement.Replace("`r`n", "`n"))
}

# Death scene, archive. eax = merc number (0..255).
Swap 'death scene archive' "mov al, [esi+0x179]`nROSTERVOICE eax`ncmp eax, 0x1e`n" @"
mov al, [esi+0x179]
HOST_HOOK HookFaceOwnEax
jz faces_death_own
ROSTERVOICE eax
cmp eax, 0x1e

"@
Swap 'death scene archive, own' "loc_3A545:`nmov eax, loc_90924`nloc_3A54A:`n" @"
loc_3A545:
mov eax, loc_90924
jmp loc_3A54A
faces_death_own:
mov eax, _guest_face_archive
loc_3A54A:

"@

# Death scene, entry name. eax = merc number.
Swap 'death scene entry' "mov al, [esi+0x179]`nROSTERVOICE eax`npush eax`npush dword loc_90930`n" @"
mov al, [esi+0x179]
HOST_HOOK HookFaceOwnEax
jz faces_death_name
ROSTERVOICE eax
faces_death_name:
push eax
push dword loc_90930

"@

# loc_65FB0. esi = merc number, used for both the archive and the entry name.
Swap 'loc_65FB0' "ROSTERVOICE esi`ncmp esi, 0x1e`n" @"
HOST_HOOK HookFaceOwnEsi
jz faces_strip_own
ROSTERVOICE esi
cmp esi, 0x1e

"@
Swap 'loc_65FB0, own' "loc_65FFC:`nmov eax, loc_91274`nACTION_CALL`ncall loc_5E8E0`nloc_66006:`n" @"
loc_65FFC:
mov eax, loc_91274
ACTION_CALL
call loc_5E8E0
jmp loc_66006
faces_strip_own:
mov eax, _guest_face_archive
ACTION_CALL
call loc_5E8E0
loc_66006:

"@

$head = "extern _guest_face_archive`nextern _HookFaceOwnEax`nextern _HookFaceOwnEsi`n`n"
[IO.File]::WriteAllText($Path, $head + $source, [Text.Encoding]::ASCII)
