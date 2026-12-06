# Leaving the sector at the screen edge: the travel arrow in the map instead of the drag
# (host part: the edge-travel section at the end of host-zoom.c; applies after patch-group.ps1 and patch-zoomflicker.ps1).
#
# The original. In loc_1CFEC (the left button held on the map, reached from loc_1D9B8) a pointer
# more than 16 pixels away from the press (loc_1D0DE .. loc_1D156: up 0xa north, right 0xb east,
# down 0xc south, left 0xd west) became the travel arrow (loc_284F1D) if loc_30FA0 (merc,
# direction) allowed it: the merc within 5 tiles of that border (tile row <= 5, column >= 51,
# row >= 51, column <= 5) and a sector beyond it (sector loc_22A039 not in the top row, right
# column, bottom row, left column of the 10 x 6 map), and on the release (loc_1D1D3 ..) loc_31344
# (merc, direction) decided for the whole team: loc_311D8 wants every other merc in the sector
# conscious (life 15 or more), within 7 tiles of him and not busy, loc_310D0 finds the entry tile
# on that border, which must be within 5 tiles of him, and in turn-based combat no enemy may be
# near (else -1 with his remark). 1: loc_315DC (merc) leaves the sector; 0: "Can't traverse
# here!" (loc_99F4B); -1: nothing more (a merc has said why). The drag triggered by accident.
#
# Now:
#  1. The drag test is skipped (a jump to loc_1D1D3 right after HookGroupDrag): a drag is a
#     selection band outside combat and an ordinary move order in combat, as a short drag was.
#  2. The tactical loop starts each pass with HookEdgeTravel (at loc_14201, before the pointer goes
#     to the map handler loc_1D9B8 or to the panels). While the pointer is on the outermost pixel of
#     the screen (the pointer limits), the view cannot scroll further that way, loc_30FA0 allows it
#     for the selected merc and loc_31344 returns 1, the game's travel arrow of that direction
#     (picture loc_A92BC) is drawn unscaled into the frame after the map (HookEdgeTravelOverlay at
#     travel_overlay, after group_overlay), against that side of the map at the pointer, while the
#     red pointer stays at the screen edge; the rest of the pass goes on at loc_14459. A left click
#     there waits for the release and goes on as the drag's release
#     did. The map's own edge does nothing special: the screen edge lies on the panels around it.
#  3. loc_31344 is called for the test with guest_travel_quiet set: its messages and remarks (three
#     calls of loc_299B8 and one of loc_27D24 in loc_311D8, loc_15910 in loc_31344) go through the
#     travel_quiet_* wrappers below, which skip them then.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$times = 1) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $times) { throw "Edge travel patch: '$what' expected $times match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

if ($source.Contains('HOST_HOOK HookEdgeTravel')) { throw 'Edge travel patch: already applied.' }
if (!$source.Contains('HOST_HOOK HookGroupDrag')) { throw 'Edge travel patch: patch-group.ps1 is not applied.' }

# loc_222B50 is the live cursor item record. Zero means the hand is empty.
# TRAV and its key share the dialog. Edge travel first tests the merc at the border.
Swap 'held item blocks traversal dialog' "loc_1CBA8:`npush ebx" "loc_1CBA8:`ncmp byte [loc_222B50], 0`nje travel_open_dialog`nret`ntravel_open_dialog:`npush ebx"
Swap 'held item blocks border travel' "loc_30FA0:`npush ebx" "loc_30FA0:`ncmp byte [loc_222B50], 0`nje travel_check_border`nxor eax, eax`nret`ntravel_check_border:`npush ebx"
# 1. No drag to travel.
Swap 'drag test' "HOST_HOOK HookGroupDrag`njnz near loc_1D1D3`ncmp byte [loc_92DE0], 0x0`n" `
    "HOST_HOOK HookGroupDrag`njnz near loc_1D1D3`njmp loc_1D1D3`ncmp byte [loc_92DE0], 0x0`n"

# 2. The arrow at the screen edge (before patch-portrait-sight.ps1 puts its hook right after loc_14201:).
Swap 'tactical loop' "loc_14201:`nmov ecx, [loc_229CDC]`n" "loc_14201:`nmov ecx, [loc_229CDC]`nHOST_HOOK HookEdgeTravel`njnz near loc_14459`n"
# The arrow, drawn unscaled into the frame after the map of the tactical redraw (the map views).
Swap 'overlay' "call zoom_snapshot`ncall group_overlay`nmov dword [_guest_zoom_busy], 0x0`n" "call zoom_snapshot`ncall group_overlay`ncall travel_overlay`nHOST_HOOK HookZoomMapCopyEnd`nmov dword [_guest_zoom_busy], 0x0`n"
# The sector overview (view mode 0) puts its picture into the frame at loc_2446A, where patch-group.ps1 draws the band.
Swap 'overview overlay' "call loc_52AE0`ncall group_overlay`nloc_2446F:`n" "call loc_52AE0`ncall group_overlay`ncall travel_overlay`nloc_2446F:`n"

# 3. The quiet test: the calls inside loc_311D8 .. loc_31550 (loc_311D8 and loc_31344).
$start = $source.IndexOf("`nloc_311D8:`n")
$end = $source.IndexOf("`nloc_31550:`n")
if ($start -lt 0 -or $end -lt $start) { throw 'Edge travel patch: loc_311D8 .. loc_31550 not found.' }
$body = $source.Substring($start, $end - $start)
$counts = @{ 'loc_299B8' = 3; 'loc_27D24' = 1; 'loc_15910' = 1 }
foreach ($routine in $counts.Keys) {
    $found = ([regex]::Matches($body, [regex]::Escape("call $routine`n"))).Count
    if ($found -ne $counts[$routine]) { throw "Edge travel patch: 'call $routine' expected $($counts[$routine]) in loc_311D8 .. loc_31550, found $found." }
    $body = $body.Replace("call $routine`n", "call travel_quiet_$($routine.Substring(4))`n")
}
$source = $source.Substring(0, $start) + $body + $source.Substring($end)

$head = "extern _HookEdgeTravel`nextern _HookEdgeTravelOverlay`nextern _HookZoomMapCopyEnd`nextern _guest_travel_quiet`n`n"
$tail = @"

; ---- patch-edge-travel.ps1: the remarks of loc_311D8 / loc_31344, skipped while the host tests ----
travel_quiet_299B8:
cmp byte [_guest_travel_quiet], 0x0
jnz travel_quiet_ret4
jmp loc_299B8
travel_quiet_ret4:
ret 0x4
travel_quiet_27D24:
cmp byte [_guest_travel_quiet], 0x0
jnz travel_quiet_ret
jmp loc_27D24
travel_quiet_15910:
cmp byte [_guest_travel_quiet], 0x0
jnz travel_quiet_ret
jmp loc_15910
travel_quiet_ret:
ret
travel_overlay:
HOST_HOOK HookEdgeTravelOverlay
ret
"@
[IO.File]::WriteAllText($Path, $head + $source + $tail.Replace("`r`n", "`n") + "`n", [Text.Encoding]::ASCII)
