# Map zoom on the tactical screen: '-' zooms the map out, '+' in, in every map view (host part:
# host-zoom.c, which also holds the logic: the Hook* functions). Once seven scripts (patch-zoom,
# -zoomout, -zoomfar, -zoomfix, -zoomstay, -zoompointer and most of -zoomflicker), each rewriting
# what the one before had put in; this is their final state. patch-zoomflicker.ps1 (after
# patch-group.ps1) adds the end of the incomplete frame, patch-scroll.ps1 the scroll speed.
#
# Every site is a call of a zoom_* label or one HOST_HOOK line (source\host\host-hook.h). The
# zoom_* labels at the end are one HOST_HOOK line each (plus the jump to the game routine they
# stand in for); they stay labels because other patches call them or anchor on their calls:
# zoom_tick, zoom_menu, zoom_snapshot (patch-group, -portrait-sight, -portraitoverlay, -options,
# -options2, -bullets2), zoom_unzoom, zoom_eff, zoom_resize, zoom_n_* (patch-portraitoverlay),
# zoom_unscale (patch-group), zoom_out_test, zoom_geometry, zoom_scale, zoom_fw .. zoom_oh,
# ZOOM_FULL_W (patch-itemlook). zoom_snapshot keeps its pushfd/pushad ... "zoom_snapshot_done:
# popad popfd ret" because patch-options, -options2 and -scroll put their code after that line.
#
# THE GAME. It draws the map into an off-screen picture and copies the visible part into the
# 320x200 frame. Its view is described by a few variables that loc_24880 (eax = top line, edx =
# columns, ebx = rows) fills in:
#     loc_229CC8 columns   loc_229CD0 rows      (tiles of 16 x 14 pixels)
#     loc_229CBC width     loc_229CC0 height    (pixels)
#     loc_229CB8 left      loc_229CC4 top       loc_229CD8 right   loc_229CDC bottom  (frame)
#     loc_229CF8 / loc_229CFC  scroll position in map pixels (map = 56 x 56 tiles)
# loc_92DDF is the view the player chose with Page Up / Page Down / Insert:
#     0 sector overview, 1 normal (14 x 12 at 48,14), 2 wide (20 x 12 at 0,14), 3 full (20 x 14).
# All drawing, scrolling and the mouse-to-tile conversion (loc_159CC) work from these variables.
#
# Each zoom step requests 1.26 times as many tiles across and down. The logical view
# stops when either pair of sector edges fills the field. The next '-' opens the original
# overview, as does Insert. '+' on the overview returns to the previous view.
# The selected level survives view changes, menus, sectors and program starts (ja-zoom.txt);
# the centre of the view stays where it was when the view changes. '+' over the shown map keeps the
# map point under the pointer (to the nearest whole tile) instead of the centre (zoom_set_pointer).
# The keys '+' / '=' and '-' used to change the music volume by one step; that is now on '0'
# (louder) and '9' (quieter). ',' and '.' (sound volume) are unchanged.
#
# ZOOMED OUT, the game draws the larger, logical view (columns, rows, width, height) into the map
# picture, while the frame rectangle stays the mode's own map area, so that the panels and every
# hit test, mouse limit and menu work as at 1x (menus over the darkened map keep the zoom level).
#  - the frame copies of the tactical redraw (loc_176C8: the 14 rows into the top-bar buffer and
#    the copy at loc_17B1D) go through zoom_copy, which draws the view scaled down (nearest pixel,
#    keeping the aspect; a difference of up to 5-6 pixels is stretched over instead of left as a
#    bar) into the frame rows the original copy would have written; the host repaints the area in
#    true colour from what zoom_snapshot hands it after every redraw (guest_zoom_info, _full,
#    _snap, _border; host-zoom.c);
#  - screen to map: loc_159CC and the two inline copies (loc_1C514, loc_24B06 in loc_248E4) convert
#    the pointer from the frame to the logical view first (HookZoomUnscale, HookZoomPointer);
#  - map to screen: loc_1FB28 / loc_1FB50 return the place where the scaled view shows the tile;
#  - the curtain effects: loc_124FC (close) works on the frame rectangle (zoom_frame_w_ebp,
#    zoom_frame_h_ecx), loc_1259C (open) draws its redraw scaled and leaves out the curtain;
#  - texts the redraw writes over the map (messages, soldier labels and hover labels, the text at
#    the pointer tile, the number at the path) and the portraits of the wide views are drawn
#    unscaled into the frame after the map (zoom_text_view, zoom_text_map, zoom_portrait), at the
#    scaled place of what they belong to and inside the map area; tile cursor, selection frame and
#    the dotted path are graphics of the map and scale with it;
#  - the 3-option dialog (loc_3E318) and the map restore in loc_4BEA6 take the map pixels under
#    their box from the frame as the scaled copy drew it (zoom_copy_map_area);
#  - a change of view mode keeps the centre (zoom_unzoom at loc_248E4); centring on a place uses
#    half the view's width instead of the fixed half widths of the normal views (zoom_half_width).
# View-dependent game logic (loc_1FC34 soldier on screen, loc_1FBDC, loc_26DB0 and loc_27204 places
# on screen, loc_3F490 / loc_3F578 centring, loc_30FA0 actions of a soldier on screen, edge
# scrolling on the frame rectangle) decides sounds, speech and texts shown for what is on screen,
# centring and edge scrolling, not game rules, and uses the view as shown.
#
# THE MAP PICTURE. The game draws the map into a picture at loc_22A4EF with 384 bytes per row and the
# view at +32,+28 (margins for sprites reaching over the edge), 252 rows: room for 20x14 tiles. The
# same memory is also the scratch of several screens. Here only the map picture moves: into the
# host array guest_zoom_pic with PIC_STRIDE bytes per row and PIC_ROWS rows, room for 56x56 tiles
# with the same margins (32 + 896 + 32 = 960, 28 + 784 + 28 = 840). PIC_VIEW is the view's top left
# (old loc_22CF0F). Converted (every use of the map picture, found by the 0x180 literal, x*3<<7 and
# imul 0x180 forms and the labels inside the picture, then classified routine by routine):
#  - the tactical redraw and everything it draws (loc_154AD .. loc_17B22: 53 stride literals,
#    45 + 4 + 1 labels, 6 x384 forms, the picture-size clip in loc_154F1);
#  - the sector overview redraw loc_23A80 .. loc_2446F (draws into the same picture);
#  - the portraits loc_320A0 (composed in the picture at frame place +33,+28, which in the wide
#    views is the map itself);
#  - the curtain opening loc_1259C, the backup of the map under the message box loc_3E318, the map
#    restore in loc_4BEA6; the tactical start clears the new picture too (zoom_clear_pic).
# Left on the old memory (self-contained scratch, the map picture is not read there): faces
# (loc_66006 group), loc_6416C / loc_64A46 .. loc_66453 (dialogue and button composition, own
# buffers), loc_28AC5 / loc_28C18 and loc_42500 group (save-unders), loc_29428 (speech bubble), all
# stride 380 and 320 uses, loc_377B0's clear. Two code fragments in loc_4147C and one in loc_64034
# that the recompiler left as bytes contain push 0x180 / loc_22A4EF; nothing reaches them.
#
# SPEED. The game advances bullets, walking and the other timed animations one step per pass of its
# main loop, and every pass redraws the map; most of a large view's redraw time went into the timer
# check the recompiler puts before every call and backward jump (about 27,000 per redraw at 56x48).
# The drawing passes of the redraw (loc_153C8 .. loc_176C8) and the blitters they use (loc_522A0 ..
# loc_524E0, loc_52DC8) no longer check the timer inside; the redraw checks it before and after.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$what, [string]$needle, [string]$replacement, [int]$count = 1) {
    $found = ([regex]::Matches($script:source, [regex]::Escape($needle))).Count
    if ($found -ne $count) { throw "Zoom patch: '$what' expected $count match(es), found $found." }
    $script:source = $script:source.Replace($needle, $replacement)
}

# Regular-expression replacements inside the text from label $from to label $to, each with its
# expected number of matches.
function Convert-Range([string]$from, [string]$to, [object[]]$rules) {
    $start = $script:source.IndexOf("`n$from`:`n")
    if ($start -lt 0 -or $script:source.IndexOf("`n$from`:`n", $start + 1) -ge 0) { throw "Zoom patch: label $from not found once." }
    $end = $script:source.IndexOf("`n$to`:`n", $start)
    if ($end -lt 0) { throw "Zoom patch: label $to not found after $from." }
    $part = $script:source.Substring($start, $end - $start)
    foreach ($rule in $rules) {
        $found = ([regex]::Matches($part, $rule[0])).Count
        if ($found -ne $rule[2]) { throw "Zoom patch: $from..$to '$($rule[0])' expected $($rule[2]), found $found." }
        $part = [regex]::Replace($part, $rule[0], $rule[1])
    }
    $script:source = $script:source.Substring(0, $start) + $part + $script:source.Substring($end)
}

if ($source.Contains('PIC_STRIDE')) { throw 'Zoom patch: already applied.' }

# ---- keys and the tactical redraw ----
# Key table: entries for '+' ',' '-' '.' then '/' '0'..'9' ':' ';' '<' '=' '>' '?' and '@'.
$free = "dd loc_1409B`n"
Swap 'key table' ("dd loc_13D0A`ndd loc_13D54`ndd loc_13CE8`ndd loc_13D2E`n" + ($free * 17) + "dd loc_13BC9`n") `
    ("dd zoom_key_in`ndd loc_13D54`ndd zoom_key_out`ndd loc_13D2E`n" + $free + "dd loc_13D0A`n" + ($free * 8) +
     "dd loc_13CE8`n" + ($free * 3) + "dd zoom_key_in`n" + ($free * 2) + "dd loc_13BC9`n")
Swap 'key handler entry' "loc_13490:`npush ebx`n" "loc_13490:`ncall zoom_tick`npush ebx`n"
Swap 'tactical redraw entry' "loc_176C8:`npush ebx`n" "loc_176C8:`ncall zoom_menu`npush ebx`n"
# Tactical notices and confirmation boxes leave the field visible behind them.
Swap 'message starts accepting clicks' "loc_27C1D:`npush 0x1`n" "loc_27C1D:`nHOST_HOOK HookNoticeInputOpen`npush 0x1`n"
Swap 'message checks completed input' "call loc_67E44`ntest eax, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_27C84" "call loc_67E44`nHOST_HOOK HookNoticeInputPoll`ntest eax, eax`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_27C84"
Swap 'message stops accepting clicks' "loc_27C84:`ncmp byte" "loc_27C84:`nHOST_HOOK HookNoticeInputClose`ncmp byte"
Swap 'tactical notice opens' "loc_27B98:`npush esi`n" "loc_27B98:`nHOST_HOOK HookZoomNoticeOpen`npush esi`n"
Swap 'tactical notice closes' "loc_27CC5:`nmov edx, 0xc41`n" "loc_27CC5:`nHOST_HOOK HookZoomNoticeClose`nmov edx, 0xc41`n"
Swap 'tactical confirmation opens' "loc_278A0:`npush esi`n" "loc_278A0:`nHOST_HOOK HookZoomNoticeOpen`npush esi`n"
Swap 'tactical confirmation closes' "loc_27AFC:`nmov al, [esp+0xc]`n" "loc_27AFC:`nHOST_HOOK HookZoomNoticeClose`nmov al, [esp+0xc]`n"
Swap 'sector battle report opens' "loc_3E58D:`nmov ah, 0x1" "loc_3E58D:`nHOST_HOOK HookZoomNoticeOpen`nmov ah, 0x1"
Swap 'sector battle report ends' "loc_3E8CA:`nxor eax, eax" "loc_3E8CA:`nHOST_HOOK HookZoomNoticeClose`nxor eax, eax"
Swap 'sector report scratch shade' "push dword 0xd8`nmov ebx, [loc_93E6C]`npush ebx`nACTION_CALL`ncall loc_52481" "push dword 0xd8`nmov ebx, [loc_93E6C]`npush ebx`nHOST_HOOK HookZoomSectorReportShade`nACTION_CALL`ncall loc_52481"
Swap 'tactical notice shade' "loc_36E85:`nACTION_CALL`ncall loc_52481`n" "loc_36E85:`nHOST_HOOK HookZoomNoticeShade`nACTION_CALL`ncall loc_52481`n"
# loc_67CD8 captures the pointer until the button is released. Preserve a pre-existing dialog's
# flag and the enclosing tracker on the guest stack, including when a button is used in a dialog.
Swap 'button captures pointer' "mov [loc_92E4F], dh`ncmp eax, 0x2`n" `
    "push dword [_guest_zoom_button_capture]`ntest cl, cl`nsetz byte [_guest_zoom_button_capture]`nmov [loc_92E4F], dh`ncmp eax, 0x2`n"
Swap 'button releases pointer' "mov [loc_92E4F], cl`npop ebp`npop edi`npop esi`npop ecx`npop ebx`nret `nloc_67E0D:" `
    "mov [loc_92E4F], cl`npop dword [_guest_zoom_button_capture]`npop ebp`npop edi`npop esi`npop ecx`npop ebx`nret `nloc_67E0D:"
Swap 'map copied to the frame' "loc_17B1D:`nACTION_CALL`ncall loc_52AE0`nloc_17B22:`n" "loc_17B1D:`nHOST_HOOK HookZoomMapCopyBegin`nACTION_CALL`ncall zoom_copy`ncall zoom_snapshot`nloc_17B22:`n"
Swap 'top rows copy' ("mov edx, loc_22CF0F`nACTION_CALL`ncall loc_52AE0`ncmp byte [loc_92DCC], 0x0`n") `
    ("mov edx, loc_22CF0F`nACTION_CALL`ncall zoom_copy`ncmp byte [loc_92DCC], 0x0`n")

# ---- screen to map, map to screen ----
Swap 'loc_159CC' "loc_159CC:`npush ebx`npush ecx`npush esi`npush edi`nmov ecx, edx`n" "loc_159CC:`nHOST_HOOK HookZoomUnscale`npush ebx`npush ecx`npush esi`npush edi`nmov ecx, edx`n"
Swap 'loc_1C514 pointer x' "mov ebx, [loc_229D00]`nmov edx, [loc_229CB8]`nmov ebp, [loc_229CF8]`n" "HOST_HOOK HookZoomPointer`nmov ebx, [_guest_zoom_px]`nmov edx, [loc_229CB8]`nmov ebp, [loc_229CF8]`n"
Swap 'loc_1C514 pointer y' "mov esi, [loc_229D04]`nmov ebx, eax`nmov edx, esi`nmov eax, [loc_229CC4]`n" "mov esi, [_guest_zoom_py]`nmov ebx, eax`nmov edx, esi`nmov eax, [loc_229CC4]`n"
Swap 'loc_24B06 pointer x' "loc_24B06:`nmov eax, [loc_229D00]`nmov ebx, [loc_229CB8]`n" "loc_24B06:`nHOST_HOOK HookZoomPointer`nmov eax, [_guest_zoom_px]`nmov ebx, [loc_229CB8]`n"
Swap 'loc_24B06 pointer y' "mov ebx, eax`nmov eax, [loc_229D04]`nmov edx, [loc_229CFC]`nsub eax, ecx`n" "mov ebx, eax`nmov eax, [_guest_zoom_py]`nmov edx, [loc_229CFC]`nsub eax, ecx`n"
Swap 'loc_1FB28' "mov ecx, [loc_229CB8]`nsub eax, ebx`nadd eax, ecx`npop edx`npop ecx`npop ebx`nret `nloc_1FB50:`n" `
    "mov ecx, [loc_229CB8]`nsub eax, ebx`nadd eax, ecx`nHOST_HOOK HookZoomScaleX`npop edx`npop ecx`npop ebx`nret `nloc_1FB50:`n"
Swap 'loc_1FB50' "mov ebx, [loc_229CC4]`nsub eax, edx`nadd eax, ebx`npop edx`npop ebx`nret `n" "mov ebx, [loc_229CC4]`nsub eax, edx`nadd eax, ebx`nHOST_HOOK HookZoomScaleY`npop edx`npop ebx`nret `n"

# ---- curtain effects ----
Swap 'loc_124FC width' "push ebp`nmov ebp, [loc_229CBC]`nxor esi, esi`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_1257B`n" `
    "push ebp`ncall zoom_frame_w_ebp`nxor esi, esi`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_1257B`n"
Swap 'loc_124FC height 1' "mov edx, [loc_229CB8]`nmov ecx, [loc_229CC0]`nmov eax, [loc_95678]`nadd edx, esi`n" "mov edx, [loc_229CB8]`ncall zoom_frame_h_ecx`nmov eax, [loc_95678]`nadd edx, esi`n"
Swap 'loc_124FC height 2' "mov eax, [loc_95678]`nmov ecx, [loc_229CC0]`nadd eax, edx`nmov ebx, 0x1`nadd eax, edi`n" "mov eax, [loc_95678]`ncall zoom_frame_h_ecx`nadd eax, edx`nmov ebx, 0x1`nadd eax, edi`n"
Swap 'loc_124FC loop' "call loc_67250`nloc_1257B:`nmov ebp, [loc_229CBC]`n" "call loc_67250`nloc_1257B:`ncall zoom_frame_w_ebp`n"
Swap 'loc_1259C' "mov al, [loc_92DD4]`nACTION_CALL`ncall loc_1CB78`nmov eax, [loc_229CC0]`n" "mov al, [loc_92DD4]`nACTION_CALL`ncall loc_1CB78`nHOST_HOOK HookZoomOpen`njnz near loc_12682`nmov eax, [loc_229CC0]`n"

# ---- the map picture: one place for its geometry ----
$header = @"
; map picture of the tactical screen (patch-zoom.ps1): host array, view at +32,+28
%define PIC_STRIDE 960
%define PIC_ROWS 848
%define PIC _guest_zoom_pic
%define PIC_VIEW (PIC + 28 * PIC_STRIDE + 32)
%if PIC_STRIDE % 3
%error PIC_STRIDE must be a multiple of 3 (x*3<<7 forms become x*3*(PIC_STRIDE/3))
%endif
extern _guest_zoom_pic
extern _guest_zoom_busy
extern _guest_zoom_button_capture
extern _guest_zoom_px
extern _guest_zoom_py
extern _HookZoomKeyIn
extern _HookZoomKeyOut
extern _HookZoomEff
extern _HookZoomResize
extern _HookZoomMenu
extern _HookZoomTick
extern _HookZoomUnzoom
extern _HookZoomOutTest
extern _HookZoomGeometry
extern _HookZoomScale
extern _HookZoomCopy
extern _HookZoomMapCopyBegin
extern _HookZoomUnscale
extern _HookZoomPointer
extern _HookZoomScaleX
extern _HookZoomScaleY
extern _HookZoomOpen
extern _HookZoomTextMap
extern _HookZoomWatchMap
extern _HookZoomTextView
extern _HookZoomPortrait
extern _HookZoomCopyMapArea
extern _HookZoomSnapshot
extern _HookNoticeInputOpen
extern _HookNoticeInputPoll
extern _HookNoticeInputClose
extern _HookZoomNoticeOpen
extern _HookZoomNoticeClose
extern _HookZoomSectorReportShade
extern _HookZoomNoticeShade

"@
$source = $header.Replace("`r`n", "`n") + $source

$stride = @(
    @('push dword 0x180\n', "push dword PIC_STRIDE`n"),
    @('\nmov (e[a-z]{2}), 0x180\n', "`nmov `$1, PIC_STRIDE`n"),
    @('loc_22A4EF', 'PIC'),
    @('loc_22CF0F', 'PIC_VIEW'),
    @('loc_22E40F', '(PIC_VIEW + 14 * PIC_STRIDE)'),
    @('\nshl (e[a-z]{2}), 0x7\n', "`nimul `$1, `$1, PIC_STRIDE / 3`n"))

# Tactical redraw: everything from the explosion drawing to the frame copies.
Swap 'picture height clip' "mov eax, 0xfc`nsub eax, edi`ncmp edx, eax`n" "mov eax, PIC_ROWS`nsub eax, edi`ncmp edx, eax`n"
Convert-Range 'loc_154AD' 'loc_17B22' @(
    @($stride[0][0], $stride[0][1], 16), @($stride[1][0], $stride[1][1], 37), @($stride[2][0], $stride[2][1], 45),
    @($stride[3][0], $stride[3][1], 4), @($stride[4][0], $stride[4][1], 1), @($stride[5][0], $stride[5][1], 6))
# Sector overview redraw.
Convert-Range 'loc_23A80' 'loc_2446F' @(
    @($stride[0][0], $stride[0][1], 4), @($stride[1][0], $stride[1][1], 22), @($stride[2][0], $stride[2][1], 22),
    @($stride[3][0], $stride[3][1], 3), @($stride[4][0], $stride[4][1], 1))
# Portraits.
Convert-Range 'loc_3212D' 'loc_323CB' @(
    @($stride[0][0], $stride[0][1], 5), @($stride[1][0], $stride[1][1], 4), @($stride[2][0], $stride[2][1], 8),
    @($stride[5][0], $stride[5][1], 4))

# Curtain opening (copies the picture's view rows to the frame).
Swap 'curtain picture' "lea ebx, [eax+0x1c]`nlea eax, [ebx*4+0x0]`nmov ecx, loc_22A4EF`nsub eax, ebx`nadd ecx, 0x20`nshl eax, 0x7`n" `
    "lea ebx, [eax+0x1c]`nimul eax, ebx, PIC_STRIDE`nmov ecx, PIC`nadd ecx, 0x20`n"
Swap 'curtain rows' "sub ebx, 0x180`ninc edx`n" "sub ebx, PIC_STRIDE`ninc edx`n"
Swap 'curtain rows 2' "mov esi, ebp`nadd edi, eax`nadd ebp, 0x180`n" "mov esi, ebp`nadd edi, eax`nadd ebp, PIC_STRIDE`n"
# Backup of the map under the message box.
Swap 'box backup' "push dword 0x180`nlea eax, [edx*4+0x0]`npush dword 0xe4`nsub eax, edx`nmov ecx, 0x50`nshl eax, 0x7`nmov edx, loc_22A4EF`n" `
    "push dword PIC_STRIDE`nimul eax, edx, PIC_STRIDE`npush dword 0xe4`nmov ecx, 0x50`nmov edx, PIC`n"
# Map restore in loc_4BEA6.
Swap 'map restore' "add edx, 0x1c`nimul edx, edx, 0x180`n" "add edx, 0x1c`nimul edx, edx, PIC_STRIDE`n"
Swap 'map restore 2' "lea ebx, [eax+0x4b]`npush dword 0x180`n" "lea ebx, [eax+0x4b]`npush dword PIC_STRIDE`n"
Swap 'map restore 3' "add edx, eax`nmov eax, [loc_95678]`nadd edx, loc_22A4EF`nadd eax, ebx`nmov ebx, 0x14`n" `
    "add edx, eax`nmov eax, [loc_95678]`nadd edx, PIC`nadd eax, ebx`nmov ebx, 0x14`n"
# The tactical start clears the old picture memory; clear the new picture as well.
Swap 'picture clear' "mov eax, loc_22A4EF`nmov [loc_92F54], edx`nACTION_CALL`ncall loc_756A0`n" `
    "mov eax, loc_22A4EF`nmov [loc_92F54], edx`nACTION_CALL`ncall loc_756A0`ncall zoom_clear_pic`n"

# ---- texts written over the map and the portraits of the wide views: unscaled when zoomed out ----
Swap 'message text 1' "lea ecx, [eax+0x20]`nmov edx, PIC`nmov eax, loc_10DA50`nACTION_CALL`ncall loc_358D0`n" `
    "lea ecx, [eax+0x20]`nmov edx, PIC`nmov eax, loc_10DA50`nACTION_CALL`ncall zoom_text_view`n" 2
Swap 'message text 2' "mov eax, loc_9A9A7`nloc_178FF:`nACTION_CALL`ncall loc_358D0`n" "mov eax, loc_9A9A7`nloc_178FF:`nACTION_CALL`ncall zoom_text_view`n"
Swap 'message text 3' "mov eax, loc_9ACB3`nloc_1794F:`nACTION_CALL`ncall loc_358D0`n" "mov eax, loc_9ACB3`nloc_1794F:`nACTION_CALL`ncall zoom_text_view`n"
Swap 'soldier labels' "mov ecx, esi`nmov eax, loc_229DE0`nACTION_CALL`ncall loc_358D0`nadd esp, 0x10`n" `
    "mov ecx, esi`nmov eax, loc_229DE0`nACTION_CALL`ncall zoom_text_map`nadd esp, 0x10`n" 2
Swap 'soldier names' "mov ebx, PIC_STRIDE`nadd eax, loc_10E290`nACTION_CALL`ncall loc_358D0`n" "mov ebx, PIC_STRIDE`nadd eax, loc_10E290`nACTION_CALL`ncall zoom_text_map`n"
Swap 'wide portraits 1' "xor edx, edx`nACTION_CALL`ncall loc_320A0`nloc_17773:`n" "xor edx, edx`nACTION_CALL`ncall zoom_portrait`nloc_17773:`n"
Swap 'wide portraits 2' "mov al, bl`nACTION_CALL`ncall loc_320A0`nloc_17790:`n" "mov al, bl`nACTION_CALL`ncall zoom_portrait`nloc_17790:`n"

# A change of view mode keeps the centre of a zoomed-out view (zoom_unzoom).
Swap 'view change' "loc_248E4:`npush ebx`npush ecx`npush edx`npush esi`npush edi`nmov cl, al`n" "loc_248E4:`ncall zoom_unzoom`npush ebx`npush ecx`npush edx`npush esi`npush edi`nmov cl, al`n"

# Centring on a place: half the view's width instead of the fixed half widths of the normal views.
Swap 'centre 1' "loc_3F521:`nmov ebp, [loc_229CF8]`nsub eax, 0x10`n" "loc_3F521:`ncall zoom_half_width`nmov ebp, [loc_229CF8]`nsub eax, 0x10`n"
Swap 'centre 2' "loc_3F613:`nmov ebp, [loc_229CF8]`nsub eax, 0x10`n" "loc_3F613:`ncall zoom_half_width`nmov ebp, [loc_229CF8]`nsub eax, 0x10`n"

# ---- speed: no timer checks inside the drawing passes of the tactical redraw ----
$start = $source.IndexOf("`nloc_153C8:`n")
$end = $source.IndexOf("`nloc_176C8:`n")
if ($start -lt 0 -or $end -lt $start) { throw 'Zoom patch: drawing passes not found.' }
$part = $source.Substring($start, $end - $start)
$checks = ([regex]::Matches($part, '\nACTION_[A-Z_]+\n')).Count
if ($checks -ne 441) { throw "Zoom patch: expected 441 timer checks in the drawing passes, found $checks." }
while ($part -match '\nACTION_[A-Z_]+\n') { $part = [regex]::Replace($part, '\nACTION_[A-Z_]+\n', "`n") }
$source = $source.Substring(0, $start) + $part + $source.Substring($end)
# The blitters the redraw uses for objects, soldiers and items (loc_522A0 .. loc_524E0) checked the
# timer at every pixel (a backward jump per pixel), and loc_52DC8 before every drawing program.
$start = $source.IndexOf("`nloc_522A0:`n")
$end = $source.IndexOf("`nloc_524E0:`n")
if ($start -lt 0 -or $end -lt $start) { throw 'Zoom patch: blitters not found.' }
$part = $source.Substring($start, $end - $start)
$checks = ([regex]::Matches($part, '\nACTION_[A-Z_]+\n')).Count
if ($checks -ne 32) { throw "Zoom patch: expected 32 timer checks in the blitters, found $checks." }
while ($part -match '\nACTION_[A-Z_]+\n') { $part = [regex]::Replace($part, '\nACTION_[A-Z_]+\n', "`n") }
$source = $source.Substring(0, $start) + $part + $source.Substring($end)
Swap 'drawing program call' "loc_52DC8:`npush esi`npush edi`nmov edi, eax`nmov eax, [esp+0xc]`nmov esi, edx`nadd edi, ecx`nmul ebx`nadd edi, eax`nACTION_CALL`ncall esi`n" `
    "loc_52DC8:`npush esi`npush edi`nmov edi, eax`nmov eax, [esp+0xc]`nmov esi, edx`nadd edi, ecx`nmul ebx`nadd edi, eax`ncall esi`n"

# Texts at soldiers and at the tile cursor.
# The watch is a single screen overlay. Keep its native renderer at 1x and draw it after the map when scaled.
Swap 'watch renderer' "loc_1632C:`npush ebx`n" "loc_1632C:`nHOST_HOOK HookZoomWatchMap`njz zoom_watch_native`nret`nzoom_watch_native:`npush ebx`n"
Swap 'soldier hover label' "lea eax, [esi+0x16e]`ncall loc_358D0`n" "lea eax, [esi+0x16e]`ncall zoom_text_map`n"
Swap 'pointer tile text' "mov eax, loc_22A444`ncall loc_358D0`n" "mov eax, loc_22A444`ncall zoom_text_map`n"

# The 3-option dialog's background and the map restore take the map pixels as the frame shows them.
Swap '3-option dialog background' "mov ebx, 0xd8`nadd edx, eax`nmov eax, [loc_93E6C]`nACTION_CALL`ncall loc_52AE0`n" `
    "mov ebx, 0xd8`nadd edx, eax`nmov eax, [loc_93E6C]`nACTION_CALL`ncall zoom_copy_map_area`n"
Swap 'map restore copy' "add edx, PIC`nadd eax, ebx`nmov ebx, 0x14`nACTION_CALL`ncall loc_52AE0`n" `
    "add edx, PIC`nadd eax, ebx`nmov ebx, 0x14`nACTION_CALL`ncall zoom_copy_map_area`n"

# ---- the zoom block: data other patches read, and one label per routine (logic in host-zoom.c) ----
$code = @'
%define ZOOM_FULL_W 896
extern _guest_zoom_snap
extern _guest_zoom_full
extern _guest_zoom_info
extern _guest_zoom_border
extern _guest_zoom_level
global _guest_zoom_vars
global _guest_zoom_geo
global _guest_zoom_normal
align 4
; the game's view number, columns, rows, pointer x and y, and the zoom level the player chose (host-zoom.c)
_guest_zoom_vars:
dd loc_92DDF
dd loc_229CC8
dd loc_229CD0
dd loc_229D00
dd loc_229D04
dd _guest_zoom_level
; where the logical view is shown in the frame rectangle (zoom_geometry; read by patch-itemlook.ps1)
_guest_zoom_geo:
zoom_fw:
dd 0
zoom_fh:
dd 0
zoom_lw:
dd 0
zoom_lh:
dd 0
zoom_ox:
dd 0
zoom_oy:
dd 0
zoom_ow:
dd 0
zoom_oh:
dd 0
; the game's own (1x) view of each mode 0..3, as last seen (zoom_tick): frame rectangle left,
; top, width, height, and columns, rows (patch-portraitoverlay.ps1 has the host write them)
_guest_zoom_normal:
zoom_n_left:
dd 0, 0x30, 0, 0
zoom_n_top:
dd 0, 0xe, 0xe, 0
zoom_n_w:
dd 0, 0xe0, 0x140, 0x140
zoom_n_h:
dd 0, 0xa8, 0xa8, 0xc4
zoom_n_cols:
dd 0, 14, 20, 20
zoom_n_rows:
dd 0, 12, 12, 14

; Key table '+' and '=', '-': one level closer / further, then the native overview.
zoom_key_in:
HOST_HOOK HookZoomKeyIn
jmp loc_1409B
zoom_key_out:
HOST_HOOK HookZoomKeyOut
jz near loc_137C8
jmp loc_1409B
; ecx = mode 1..3 -> eax = the level shown in that mode
zoom_eff:
HOST_HOOK HookZoomEff
ret
; eax = level whose size the view of the current mode gets (the centre stays); keeps every register
zoom_resize:
HOST_HOOK HookZoomResize
ret
; start of every tactical redraw
zoom_menu:
HOST_HOOK HookZoomMenu
ret
; start of the tactical key handler: the player's zoom level back on the game's own view
zoom_tick:
HOST_HOOK HookZoomTick
ret
; start of loc_248E4 (al = new view mode): a zoomed-out view keeps its centre
zoom_unzoom:
HOST_HOOK HookZoomUnzoom
ret
; eax = half the view's width in whole tiles (centring on a place, loc_3F490 and loc_3F578)
zoom_half_width:
mov eax, [loc_229CBC]
shr eax, 1
and eax, 0xfffffff0
ret
; the tactical start clears the old picture memory (loc_377B0); the map picture as well
zoom_clear_pic:
pushad
cld
mov edi, PIC
mov ecx, PIC_STRIDE * PIC_ROWS / 4
xor eax, eax
rep stosd
popad
ret
; ZF clear (jnz) when the view is a zoom-out view; keeps every register
zoom_out_test:
HOST_HOOK HookZoomOutTest
ret
; zoom_fw .. zoom_oh from the view variables
zoom_geometry:
HOST_HOOK HookZoomGeometry
ret
; the logical view scaled into a picture of the frame rectangle: edi = its top left, ebp = bytes
; per row, rows ebx up to ecx (exclusive); zoom_geometry must have run
zoom_scale:
HOST_HOOK HookZoomScale
ret
; in place of loc_52AE0 for the frame copies of the tactical redraw
zoom_copy:
HOST_HOOK HookZoomCopy
jz near loc_52AE0
ret 0x8
; eax = x, edx = y in the frame -> the same point of the logical view
zoom_unscale:
HOST_HOOK HookZoomUnscale
ret
; size of the frame rectangle (the curtain effect of loc_124FC works on it)
zoom_frame_w_ebp:
mov ebp, [loc_229CD8]
sub ebp, [loc_229CB8]
inc ebp
ret
zoom_frame_h_ecx:
mov ecx, [loc_229CDC]
sub ecx, [loc_229CC4]
inc ecx
ret
; in place of loc_358D0 for texts over the map: zoomed out they are kept for after the map
zoom_text_map:
HOST_HOOK HookZoomTextMap
jz near loc_358D0
ret 0x18
zoom_text_view:
HOST_HOOK HookZoomTextView
jz near loc_358D0
ret 0x18
; in place of loc_320A0 for the portraits the wide views draw over the map
zoom_portrait:
HOST_HOOK HookZoomPortrait
jz near loc_320A0
ret
; in place of loc_52AE0 where the source is the map picture at a frame place
zoom_copy_map_area:
HOST_HOOK HookZoomCopyMapArea
jmp loc_52AE0
; after every tactical redraw that reached the frame: the host's copies, then the kept overlays
; (keeps every register and the flags; the line after zoom_snapshot_done is where other patches
; put their code)
zoom_snapshot:
pushfd
pushad
HOST_HOOK HookZoomSnapshot
zoom_snapshot_done:
popad
popfd
ret
'@
$source = $source.TrimEnd("`n") + "`n" + $code.Replace("`r`n", "`n") + "`n"
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
