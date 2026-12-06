# Spoken descriptions for added items (see host-mods-speech.c).
#
# The description routine loc_25D20 picks the speech archive by item number: MONEY for 111,
# 1_54 below 55, 55_81 below 82, 82_135 for everything else. With this patch, items 136 and up
# take the archive name from the host table guest_speech_archives (8 bytes per item number),
# which names the archive the host built for the item, or 82_135 when it has no recording.
# The entry name ("<item>.8", or "<item>_<units>.8" for items that stack) is built by the game
# as before.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "Speech patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

# eax = item number (0..255); esi receives the archive name that is appended to "INV\".
Swap 'archive of an added item' "loc_25E3E:`nmov esi, loc_9054C`nloc_25E43:`n" "loc_25E3E:`nmov esi, loc_9054C`ncmp eax, 0x88`njb loc_25E43`nlea esi, [eax*8+_guest_speech_archives]`nloc_25E43:`n"

$head = @"
extern _guest_speech_archives

"@
[IO.File]::WriteAllText($Path, $head.Replace("`r`n", "`n") + $source, [Text.Encoding]::ASCII)
