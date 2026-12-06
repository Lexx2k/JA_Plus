# Larger directories for the game's archives (see host-mods-speech.c for the arrays).
#
# Every archive the game opens through loc_53338 has a 32-byte header place (name, number of
# places at +16, used places including the header at +20) followed by 32-byte entries (name[16],
# offset, size). The loader read a fixed number of places (ecx) into a fixed buffer with one
# fread of ecx * 32 bytes and failed when the file was shorter. Two buffers change:
#   - speech archives (NAMES\, AIM\, DAY\, PST\, SNDS\, INV\, JAC\, QST\, WPRO\ ...): 80 places at
#     loc_10C6D8 become 256 places in guest_speech_dir (read in loc_5C0EC and in the script
#     command that opens a named speech archive, file name in loc_337918);
#   - the DAT archives of the second handle (TITLE, SANIM, SANIM2, OFFICE, MF1, MF2, STAB, MFX ...):
#     44 places at loc_10C158 become 128 places in guest_dat_dir.
# The loader now reads up to ecx places and accepts a shorter file (at least the header place),
# limits the used count in the header to the places actually read (an archive larger than the
# buffer loses its last entries instead of being read past the buffer), and checks the "file is
# only a directory, take the data from the CD" case against the archive's own place count, as
# the original did with the fixed count. The lookup (loc_534A4) walks the used count, so archives
# with 80 or 44 places from the disc work unchanged. MAIN.DAT (256 places, guest_main_dir) and
# the 16-place ENDSAB archive (loc_5D0EC) keep their buffers and get the same tolerant read.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
if ($source.Contains('_guest_speech_dir')) { throw 'Archives patch: already applied (guest_speech_dir is in the listing).' }

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "Archives patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

# The loader: fread(buffer, 1, places * 32) instead of fread(buffer, places * 32, 1); what the read
# gave is checked and limited by HookArchiveDirRead (host-mods-speech.c, source\host\host-hook.h): ZF = 1
# the directory is usable, ZF = 0 nothing was read (the original's own failure code follows).
Swap 'directory read' (
    "loc_533C8:`nmov edx, [esp+0x28]`nmov ebx, 0x1`nmov ecx, eax`nmov eax, [esp+0x20]`nshl edx, 0x5`n" +
    "ACTION_CALL`ncall loc_758AD`ncmp eax, 0x1`nACTION_CONDITIONAL_JUMP_FORWARD`njz loc_533F2`nmov eax, 0xfffffffe`n") (
    "loc_533C8:`nmov ebx, [esp+0x28]`nmov edx, 0x1`nmov ecx, eax`nmov eax, [esp+0x20]`nshl ebx, 0x5`n" +
    "ACTION_CALL`ncall loc_758AD`nHOST_HOOK HookArchiveDirRead`njz near loc_533F2`nmov eax, 0xfffffffe`n")

# Read counts: speech 0x50 -> 0x100 (two loaders), DAT 0x2c -> 0x80 (three loaders).
Swap 'speech read count' "mov ecx, 0x50`nmov ebx, loc_10C6D8`n" "mov ecx, 0x100`nmov ebx, loc_10C6D8`n" 2
Swap 'DAT read count' "mov ecx, 0x2c`nmov ebx, loc_10C158`n" "mov ecx, 0x80`nmov ebx, loc_10C158`n" 2
Swap 'TITLE.DAT read count' "mov ecx, 0x2c`nmov [loc_33796C], ah`nmov eax, loc_91290`nmov ebx, loc_10C158`n" "mov ecx, 0x80`nmov [loc_33796C], ah`nmov eax, loc_91290`nmov ebx, loc_10C158`n"

# Every reference to the two buffers moves to the host arrays.
foreach ($pair in @(@('loc_10C6D8', '_guest_speech_dir', 25), @('loc_10C158', '_guest_dat_dir', 42))) {
    $found = ([regex]::Matches($source, $pair[0] + '\b')).Count
    if ($found -ne $pair[2]) { throw "Archives patch: expected $($pair[2]) references to $($pair[0]), found $found." }
    $source = [regex]::Replace($source, $pair[0] + '\b', $pair[1])
}

$head = "extern _guest_speech_dir`nextern _guest_dat_dir`nextern _HookArchiveDirRead`n"
[IO.File]::WriteAllText($Path, $head + $source, [Text.Encoding]::ASCII)
