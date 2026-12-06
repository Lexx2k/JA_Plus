# No flicker of what is drawn over a zoomed-out map (applies on top of patch-zoom.ps1 and
# patch-group.ps1; host part: host-zoom.c).
#
# The host presents the frame from inside the game's timer check (SR_CheckTimer -> HostTick ->
# pump_display), which can run at any check point of a redraw pass. Zoomed out, a pass first draws
# the scaled map into the frame (zoom_copy) and only then the texts and portraits kept for after
# the map (zoom_overlays, which check the timer inside the text drawing), the game's pointer and
# the group rectangle (group_overlay). A presentation between the two showed the map without them,
# so they flickered, the more so the faster the passes run.
#
# The pass marks the frame as incomplete (guest_zoom_busy) from its first scaled copy
# (HookZoomCopy) to the end of group_overlay (here; the start of every redraw, HookZoomMenu, clears
# it too); while it is marked, the host presents the last complete image again instead of the
# frame. At 1x nothing changes (the flag is never set). This script only adds the end of the pass,
# which lies after patch-group.ps1's group_overlay.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$count = 1) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $count) { throw "Zoom-flicker patch: '$what' expected $count match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

if ($source.Contains("mov dword [_guest_zoom_busy], 0x0`nloc_17B22:")) { throw 'Zoom-flicker patch: already applied.' }
if (!$source.Contains("extern _guest_zoom_busy`n")) { throw 'Zoom-flicker patch: patch-zoom.ps1 is not applied.' }

Swap 'pass end' "call zoom_snapshot`ncall group_overlay`nloc_17B22:`n" "call zoom_snapshot`ncall group_overlay`nmov dword [_guest_zoom_busy], 0x0`nloc_17B22:`n"
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
