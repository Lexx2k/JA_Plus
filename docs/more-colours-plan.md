# More colours: implementation plan

Written 2026-11-28. Nothing in the project was changed for this plan, nothing was built or run. It builds on `true-colour-drawing-study.md` (written earlier the same day, before map zoom, the bullet tracer and the letterboxed window existed) and checks that study against the host source and the patched game code as they are now in `temp\sr-probe\windows-host\` (`seg01.inc` of 22:32, `host.c`, `host-zoom.c`, `host-menu.c`, `host-mods-pictures.c`, `host-mods-faces.c`, `host-mods-data.c`, `host-mods-window.c`, `startup.asm`, the `patch-*.ps1` scripts). Statements marked "not verified" come from the study or from reasoning, not from reading the code for this plan.

Terms used throughout:

- **Frame**: the 320 x 200 picture the game draws into, at address `0xA0000`, one byte per pixel.
- **Index**: the value of such a byte, a number 0-255 that names a colour of the current **palette** (256 RGB colours, one palette per screen). The host turns indices into colours when it shows the frame.
- **Buffer**: any other pixel memory the game draws into before copying to the frame (the off-screen page, the inventory work buffer, the map picture and so on).
- **Blit routine**: one of the game's small hand-written routines that copy or fill rectangles of pixels.
- **Remap table**: a 256-byte table that turns an index into another index while a picture is drawn (merc clothing colours, text colours, darkening, greying out).
- **Colour key**: an index with a special meaning when drawing: 0 is see-through, 23 is a shadow (darken what is under it), 24 and 28 play the same roles for figures on the map.
- **Hook**: a few lines inserted into the game code (`seg01.inc`) by a `patch-*.ps1` script, usually a call into a host function written in C.
- **Capture modes** of the probe (`capture <n> <mode>` in a `JA_PROBE_EVENTS` file): mode 0 writes the raw 8-bit frame with its palette (`capture_frame_to`), mode 1 runs the window's real paint code into a bitmap (`WM_PRINTCLIENT` through `window_message`), mode 2 copies what is on the screen (needs a visible window, so not used in tests).

## 1. Goal

Pictures added to the game, and new art for original pictures, should appear in their own full colours instead of being reduced to the colours of the current screen's 256-colour palette: portraits and small faces of added mercs, added item pictures (numbers 118 and up), and later screen and panel art, Micky's screen, the main menu, and map tiles. What stays as it is: the game still works at 320 x 200, still draws its 8-bit frame exactly as today (so every palette trick, fade and colour cycle keeps working), and pictures without true-colour art look exactly as they do now.

One thing to be clear about from the start: the original Jagged Alliance and Deadly Games art is itself 256-colour art made for these palettes, so it gains nothing. The Deadly Games portraits use the same palette as the original portraits (`host-mods-data.c`, `graphics.json` of Micky: 0 differing entries for portraits and the map palette). The gain is for art that was never in a palette: new portraits, new item pictures, repainted or upscaled screens.

## 2. The routes

### Route A: keep the 8-bit frame, add a true-colour twin beside every pixel buffer

How it works. Every pixel buffer keeps its 8-bit content and meaning. Beside it the host keeps a second plane, the **twin**, with four bytes per pixel: red, green, blue and the index the pixel had when its colour was set. A twin entry counts only while its stored index still equals the byte in the 8-bit buffer, so any routine that has not been converted and overwrites a pixel with a different index makes the true colour vanish by itself, and the pixel falls back to its palette colour. The blit routines are changed to copy twin entries along with the bytes. Where true-colour art exists, the host fills the twin of the picture's memory from a PNG while the 8-bit memory gets the palette-reduced version, as it does today. When the window is painted, a **composer** in the host builds a 32-bit 320 x 200 image: the twin colour where the twin is valid (scaled by the current fade), the palette colour everywhere else.

Code it touches. The blit routines (about 30 according to the study, around `loc_522A0`-`loc_53204`, plus the FLIC decoder and the tile programs), about 27 inlined page copies (study's count, not recounted), the game's own patch code that writes pixels (`zoom_scale`, `zoom_snapshot`, the rubber band of `patch-group.ps1`), the PCX loader `loc_532BC`, the fade and cycling routines (`loc_52908`, `loc_528AC`, `loc_528DC`), and on the host side every paint path in `host.c`'s `WM_PAINT` (`HostMenuPaint`, `HostZoomPaint`, `tracer_plain` in `host-zoom.c`, the plain `StretchDIBits`) plus the picture loaders (`host-mods-pictures.c`, `host-mods-data.c`, `host-menu.c`).

What it enables. Full colour picture by picture and screen by screen, starting with the smallest case. Fades, colour cycling, remap tables and colour keys keep working because the indices are still there. The 8-bit frame stays byte-identical, so mode 0 captures keep proving that game behaviour is unchanged.

What it cannot do. Pixels whose colour the game computes from indices (merc clothing through remap tables, text colours, line colours, the title effects that count indices up and down) stay palette colours until a colour rule is written for each. It does not raise the resolution: true colour at 320 x 200 only (a later extension to several twin pixels per game pixel is possible, see the decisions). A stale twin entry whose stored index happens to equal a new index written by an unconverted routine shows an old colour (remedies in stage 1).

Risk: low to medium, and visible per stage, because a missed routine degrades to today's look instead of to garbage.

Size: stage 0 and 1 together are roughly the size of `patch-zoomfar.ps1` plus a new host file of a few hundred lines; the whole route touches every blit routine once with a small, uniform change. Estimate, not measured.

### Route B: draw true-colour pictures over the finished frame in the host

How it works. The game's drawing is left alone. The host learns where known pictures end up on the frame and paints their true-colour version over the 8-bit frame when composing the window, as `host-zoom.c` already does for the zoomed-out map (it repaints the map area from the logical view and keeps whatever the game drew over it, detected by comparing the frame with a snapshot of the map copy, `drawn_over` in `zoom_view`). Two ways to learn the places: hooks at the routines that draw a given picture (for item pictures `loc_46750`), or searching the frame for the 8-bit pattern of each known picture.

Code it touches. A few draw routines and the host paint path only.

What it enables. Quick results for a picture that is drawn straight into the frame at a fixed place.

What it cannot do. Most pictures are not drawn into the frame. Item pictures, for example, are drawn by `loc_46750` into the inventory work buffer (`[loc_93E6C]`) or the off-screen page (`[loc_93E60]`), checked at all 8 call sites, and reach the frame only through later copies. Following them through those copies is what route A does; without it the host loses track. Pattern search breaks on partly covered pictures (the pointer, a text box), on remapped shadows and on pictures that share their pattern. Every new kind of picture needs its own code. The hand-over note (`editor-and-mods-status.md`, backlog item 7) also records that the user chose to change the game's own drawing routines rather than to overlay in the host.

Risk: low per picture, high as a general method. Size: small per picture, growing with every picture kind.

### Routes not pursued

- **Convert every buffer and routine to 32 bits.** Every routine, about 1,000 call sites that compute byte offsets, all 34 remap tables, fades, cycling, the tile programs and the FLIC decoder must be redone before the first picture appears, and the 8-bit regression captures stop working. Study option (a); still not realistic.
- **A palette-number plane** (each pixel carries an index plus the number of the palette it belongs to). Same plumbing as route A for less gain: every picture stays at 256 colours. Study option (b).
- **Better use of the existing palette.** Today an imported portrait may only use the colours that the original portraits use (`portrait_colours` in `host-mods-data.c`), an item picture any colour of `PANELS.PCC` except 0 and 23 (`host-mods-pictures.c`). Unused palette entries of a screen could be given to added art. The gain is a few colours on some screens, and new entries have no meaning in the remap tables. A cheap improvement, not "more colours".

## 3. Recommendation

Route A, the twin plane. Reasons:

- It is the only route that follows a picture through the off-screen buffers and copies, which is where nearly every picture goes before the frame.
- It works in small, separately testable stages and fails gently: whatever is not converted looks as it does today.
- It keeps the 8-bit frame identical, so the existing kind of test (mode 0 capture compared with a known-good build) still proves the game's behaviour is unchanged.
- It matches the user's earlier choice of changing the game's drawing routines.

The study's twin-plane recommendation still holds with the current host code, and the newer code makes it easier in two places: the zoomed-out map path already composes a 32-bit window image (`HostZoomPaint`), and the main loop is single-threaded (see below). What in the study is outdated or should be corrected:

1. **The tactical map picture moved.** `patch-zoomfar.ps1` moved the map picture from `loc_22A4EF` (stride `0x180`, view at `loc_22CF0F`) into the host array `guest_zoom_pic` (`PIC_STRIDE` 960 bytes per row, `PIC_ROWS` 736, view at `PIC_VIEW` = +32,+28; `%define PIC` in `seg01.inc`). `loc_22A4EF` remains only as scratch memory (save-unders, faces, the main-menu sprite sheet `_guest_menu_sprites`, dialogue composition). Everything in the study's stage 3 that names `loc_22A4EF`, `loc_22CF0F` or stride `0x180` for the map now means `guest_zoom_pic` / `PIC_VIEW` / `PIC_STRIDE`. The sprite-sheet move of `patch-zoomout.ps1` (`zoom_take_sheet`, `guest_zoom_sheet`) is gone in the current build; the sheet is back at `loc_241EF0`.
2. **New pixel writers exist** that the study could not know: `zoom_copy` replaces 4 of the tactical redraw's calls to `loc_52AE0` and, when zoomed out, `zoom_scale` writes the scaled map byte by byte into the frame; `zoom_snapshot` copies the logical view into `guest_zoom_full` (896 bytes per row) and a scaled copy into `guest_zoom_snap`; `zoom_overlays` draws kept texts and portraits after the map; `patch-group.ps1` draws the rubber band straight into the frame with `rep stosb`. All of these are our own patch code and easy to convert, but they must be on the list.
3. **There are four paint paths, not two.** `WM_PAINT` in `host.c` letterboxes the picture (`HostWindowPicture` in `host-mods-window.c`, black bars with `PatBlt`, origin moved with `SetViewportOrgEx`) and then uses `HostMenuPaint`, or `HostZoomPaint` (zoomed-out map, 32-bit), or `tracer_plain` inside `HostZoomPaint` (1x with a bullet tracer: `StretchDIBits` of the 8-bit frame, then tracer pixels with `FillRect`, colours blended against `palette[frame[...]]`), or plain `StretchDIBits`. Each of these reads the palette colour of a frame byte directly and must read the composed colour instead. The letterbox itself is unaffected: it only places the 320 x 200 image.
4. **The main menu is not drawn in true colour today.** `host-menu.c` reads two 8-bit indexed PNGs (`sky.png`, `labels.png`) into the game's buffers, and `HostMenuPaint` stretches the 8-bit frame through a back buffer. `host-menu-shader.c` (Direct3D) exists but is not compiled or linked by `build-host.cmd`.
5. **Finding the twin is simpler than a page table.** The study proposed a page table over guest addresses. The host is now linked with `/base:0x10000000` and ASLR on (`DllCharacteristics` 0x8140 in `ja-host.exe`); the game's data (`dseg02`, 0x2AA730 bytes) and the host arrays it draws into (`.data`, 0xA50584 bytes, holding `guest_zoom_pic`, `guest_zoom_full`, the added item pictures, `guest_extra_faces`) are all inside one image, plus the frame at `0xA0000`. A twin per registered range, found by a range check, is enough. Memory: twins for `dseg02` and the frame are about 11 MB; the large host arrays can be registered one by one (the map picture's twin is about 3 MB, the logical view's about 2.4 MB).
6. **The tearing risk is smaller than the study feared.** The study worried that the composer could see a pixel between the write of its byte and the write of its twin. Presentation runs on the game's own thread: `SR_CheckTimer` in `startup.asm` calls `HostTickImpl`, which pumps messages and paints. If each converted routine writes both planes inside one host C call (no `SR_CheckTimer` inside it), the two planes can never be seen out of step. Tearing between whole routines stays as it is today.
7. **Art folders named in the study are gone.** `game\art\` (including `game\art\modern\tiles` and `flic`) was deleted on the user's word. The conversion scripts remain (`temp\art-conversion\`, `temp\animation-conversion\`, `temp\palette-conversion\convert-tiles.cjs`) and can regenerate the sheets when needed.
8. **Call counts moved a little**: `loc_52AE0` 156 calls (study 160; 4 now go through `zoom_copy`), `loc_358D0` 311 (319), `loc_52908` 57 (55), `loc_674B0` 32 (30), `loc_756A0` 80 (78), `loc_176C8` 23 (21). The other counts I checked match.

## 4. Staged plan for route A

Common to every stage:

- New host file `host-colour.c` (with `host-colour.h`) holds the twin memory, the composer and the PNG fills; new patch scripts `patch-colour*.ps1` run last in `build-and-probe.ps1`. `host.c` and `host-zoom.c` get small, marked edits only, because another session edits `host.c` often.
- Converted blit routines become host C functions called through the existing `host_call` pattern of `startup.asm` (switch to the host stack, cdecl arguments), so that both planes are written in one call. Each patch checks its number of replacements, as all existing patch scripts do (`Swap` with an expected count).
- A setting `"trueColour": 0/1` in `settings.json` switches the composer off (proposed; see decisions).
- Tests run hidden: `JA_HIDE_DISPLAY=1`, as `%TEMP%\claude\jaed-stage\run.ps1` sets it, never full screen. Each stage compares mode 0 captures with the previous build (8-bit unchanged) and mode 1 captures with expectations (true colour where art exists, otherwise identical to the previous build's mode 1). Whether two runs with the same timed events give byte-identical mode 0 captures was not verified; first run the baseline build twice and compare, and if moving screens differ, compare static screens (inventory open, A.I.M. page) only.
- Proposed test aid in stage 0: capture mode 3, the composed 320 x 200 image unscaled (one line in `post_probe_events`), so that pixels can be compared with a PNG exactly, independent of window size and letterbox.

### Stage 0: twin memory and composer (no visible change)

Files: `host-colour.c/.h`; edits in `host.c` (`WM_PAINT`: the plain path presents the composed 32-bit image; `set_video_mode` also clears the frame's twin; capture mode 3), `host-zoom.c` (`paint_map`, `tracer_plain`, `bullet_minimum`, `tracer_lines` take colours from the composed image instead of `palette[...]`), `host-menu.c` (`HostMenuPaint` stretches the composed image); `patch-colour0.ps1`.

Hooks in `seg01.inc`:

- `loc_52908` (fade; arguments as in the study: palette, output copy, denominator, from, to): report the current level and denominator to the host. Where exactly the per-step value is ready inside the loop (around `loc_529CD`-`loc_529E9`) is a guess; the entry and the arguments are verified.
- `loc_528AC` and `loc_528DC` (rotate a palette range; `eax` palette, `edx` and `ebx` the range ends, read from the code): report the range as cycling for that screen, so the composer uses the palette for indices in it. Alternative without hooks: the host sees every DAC write in `X86_OutPortProcedureImpl` (start index at port `0x3C8`) and could treat partial writes as cycling; less exact.
- None else. Twin entries start as "no match", so the composer's output equals today's picture.

Composer rule per pixel: twin colour scaled by the fade level if the twin's stored index equals the byte and the index is not in a cycling range, otherwise the palette colour. Fast path: when no valid twin entry exists in the frame (a counter kept by the fill functions), present the 8-bit frame as today.

Test: combat save (`temp\test-saves\combat-1`, scripted path in `testing-with-saves.md` and the hand-over note: Escape at 1.9/4.2/6.7 s, one click at probe (452,198) at 10 s), captures in mode 0 and mode 1 on the main menu, the office, the tactical map at 1x and at a zoomed-out level (keys 107/109 as in `zf-events.txt`), the sector overview, with a shot fired for the tracer. Expect mode 0 identical to the previous build and mode 1 identical to the previous build's mode 1. A debug switch (`JA_TWIN_DEBUG=1`, proposed) fills a test rectangle of the frame's twin with a colour ramp to prove the composer, fades and letterbox work; check that the ramp fades with the screen and disappears on the next screen.

What could break: zoom presentation (the "show the last complete image" path while `guest_zoom_busy` is set must keep working), the bullet tracer colour (taken from the palette colour of the bullet's index; keep that), paint time per frame (the composer adds a 64,000-pixel pass; `JA_ZOOM_STATS=1` reports paint time), the menu back buffer, captures (mode 1 must go through the composer because it calls the real paint code).

### Stage 1: added item pictures in true colour (inventory and the pointer)

Visible result: an item with a picture number 118 or higher shows its PNG colours in the merc's inventory and when carried on the pointer.

Files: `patch-colour1.ps1`; in `host-colour.c` the twin-carrying versions of the routines below; `host-mods-pictures.c` keeps the decoded RGBA of each `pictures\<n>.png` and fills the twin of its slot in the `pixels` array (pixels with alpha below 64 stay see-through, 64-199 stay the shadow index 23 with no twin, the rest get their own colour plus the reduced index).

Hooks in `seg01.inc` (labels verified unless noted):

- `loc_52AE0`, opaque rectangle copy: whole body replaced by a call to the host copy (both planes). This also covers `zoom_copy` at 1x, which jumps to it.
- `loc_522E4` (copy through a remap table, skip key 0) and `loc_5232D` (the text drawer's variant): copy the twin where the table leaves the index unchanged, otherwise write "no match". This keeps text colours, the item shadow (entry 0x17 set by `loc_46750`) and the cursor shadow palette-based.
- `loc_522A0` (copy with see-through colour): copy the twin for drawn pixels.
- The inlined page copies (`repne movsd` / `repne movsb` with fixed sizes such as `0xFA00`, `0xB680`, `0xB2C0`; sites listed in the study, for example `loc_46BF4`, `loc_46C1C`, `loc_42148`, `loc_652B8`): replace each sequence by a macro that also copies the twin. The list must be re-checked against the current `seg01.inc` (not recounted).
- `loc_52AB4` (rectangle fill): write "no match". `loc_756A0` (memset, 80 calls) is left alone if the host never gives a true-colour pixel the reduced index 0: then clearing to 0 always invalidates by itself. Make that a rule of every fill function.
- Item picture source: `PICPTR` (from `patch-pictures.ps1`) already sends numbers 118 and up to `guest_pic_ptr`, so no further hook is needed.
- Stale-twin remedy: when a fade reaches level 0, mark the frame and the off-screen page `loc_25CDB8` "no match". Which screens fade out before redrawing is not known (study, section 8); check per screen tested.

Test: start the combat save with `JA_TEST_HAND` (`host-mods-weapons.c`; for example `0:<added item>:1:100`) to put an added item whose picture is 118 or higher into the first merc's hand; open the merc's inventory, pick the item up with the pointer; captures mode 0, 1 and 3. Expect mode 0 identical to stage 0's, and in mode 3 the item's rectangle equal to the PNG colours except the shadow pixels. Which screen shows the hand item with the fewest steps is to be found in the first test (not verified). Also check that `JA_TEST_HAND` works with the chosen item (the hand-over note mentions an exit with item 11).

What could break: everything that uses `loc_52AE0` (156 calls), so run the broad stage 0 test set again; save-unders under the pointer (`loc_67A28` saves the pixels under the pointer, `loc_67848` puts them back; if the put-back does not go through a converted routine, the twin under the pointer is lost and the picture falls back to palette after the pointer passes; not verified); zoomed-out map (no effect expected at this stage, the map picture has no twin yet); saves (no effect: twins live in host memory and are never saved; whether any save block contains pixel memory was not checked, but a restored 8-bit pixel without twin simply shows its palette colour).

### Stage 2: portraits and small faces of added mercs

Visible result: on the A.I.M. screen, the team panel and the tactical portraits, added mercs (67-98) show their portraits and small faces in PNG colours; dead or absent added mercs are greyed in true grey.

Files: `patch-colour2.ps1`; `host-mods-data.c` keeps the RGBA of `portraits\<id>.png` and `<id>-face.png` and registers them with `host-colour.c` by archive entry name (the portrait is entry `<id>` in the generated `DAT\MAIN.DAT`); the small faces are filled into the twin of `guest_extra_faces`.

Hooks:

- `loc_532BC` (find a PCX entry with `loc_534A4`, decode it with `loc_52F9C`; 68 calls): after a successful `call loc_52F9C` (the `jz loc_532F5` path), call the host with entry name, destination and stride; the host fills the twin of the decoded rectangle when it has a picture for that name, otherwise marks it "no match". Which register or stack slot holds the name at that point is a guess (the study gives the arguments of `loc_52F9C` as file, directory, name, destination, stride); log the names in a first run to confirm.
- `loc_52481` (remap a rectangle in place): for table 30 (greying, used by `loc_21648`) convert the twin to grey; for the darkening table 28 multiply by the factor the table implies (palette colour of `table[i]` against that of `i`); for other tables write "no match".
- The portrait's eye and mouth frames are pasted over the face while the merc blinks or talks; if that goes through `loc_52AE0` it is covered, otherwise it needs its own hook (not verified; look at the routines around `loc_28898`).

Test: A.I.M. screen through the scripted new-game path (`testing-with-saves.md`; `aim.ps1` in the test harness), paging to an added merc; the combat save after hiring is harder, so use a save with an added merc on the team if one exists (not checked). Captures mode 0, 1, 3. Expect: faces in PNG colours, mode 0 unchanged.

What could break: every PCX load now calls the host (68 sites; cost is a name lookup); dead-merc greying; text boxes darkened over pictures (`loc_36DFC` uses `loc_52481` with table 28); the face animation strips (`<merc>-talk.png`, packed into `DAT\MFX.DAT` by `host-mods-faces.c`) stay palette pictures in this stage.

### Stage 3: all still pictures, Micky's screen and the main menu

Visible result: any PCX entry of the game can be replaced by a true-colour PNG from the data folder (screen backgrounds, panels, sheets), the main menu sky can be full colour, and Micky's screen (when it is built) can use full-colour art.

Files: `patch-colour3.ps1`; `host-colour.c` looks up overrides by archive and entry name in a data folder (name and layout are a decision below); `host-menu.c` fills the twin of the menu background from a full-colour `sky.png` when the PNG is not indexed (`HostMenuBegin` copies the sky into the game's background buffer).

Hooks: none new for PCX pictures (stage 2's `loc_532BC` hook covers them); twin carrying in `loc_52B7C`/`loc_524B9` (scaled copy), `loc_523CE` (half-size copy), `loc_52C10`/`loc_52C98` (dissolve), `loc_52425` (sprite blit with a second key that darkens the destination: darken the destination twin), optionally `loc_46750`'s shadow as a blend with the destination twin.

Test: office, island map, statistics, save/load lists, the main menu (the menu runs before any input, so a capture at a fixed time after start works), each with one override PNG supplied in a test data folder (`JA_DATA_DIR`). Expect the override's colours on that screen, everything else unchanged, fades still fading the override.

What could break: screens with colour cycling over large ranges (sunset and sunrise, `loc_29F44` and `loc_2A268`, cycle 3-0xFF) would freeze true-colour art there, because cycling indices use the palette; keep those screens palette-based or accept still art. The menu highlight is a sprite-sheet swap and keeps working. Text drawn over a true-colour background stays palette text (fine). Micky's button sheet is drawn by colour number (see `game\data\micky\graphics.json`), so it stays palette art unless redrawn.

### Stage 4: the tactical map

Visible result: map tiles drawn from true-colour tile art at 1x and when zoomed out, including the box-filtered zoom-out view; figures, objects with shadows and animated (cycling) tiles keep working.

Files: `patch-colour4.ps1`; tile art loaded and decoded at tile-set load (`loc_36EA0` loads `DAT\TILESn.DAT`); `host-zoom.c` reads the twin of `guest_zoom_full` in `paint_map`.

Hooks:

- `loc_52DC8` (runs a tile program with `call esi`; 37 calls): keep the program for the 8-bit plane and add the twin from decoded tile pixels, or replace the program by a host tile blit that writes both. The tile programs do not clip; the blit must not either (the map picture has margins for that).
- Register `guest_zoom_pic` for a twin; convert `zoom_snapshot`'s copy loop (twin of `guest_zoom_full`) and `zoom_scale` (twin of the frame's map area; needed for the 1x path and for the rows outside `HostZoomPaint`'s repaint), `zoom_overlays`, the rubber band of `patch-group.ps1` (write "no match").
- `loc_165E8` (figures through `loc_52425` with the figure's remap table) stays palette; `loc_163F8` (objects) gets the `loc_52425` twin from stage 3.
- Darkening of the whole view under menus (`loc_176C8`, flags `loc_93DBE`, `loc_9300C`) is `loc_52481` with table 28, converted in stage 2.
- Cycling ranges of the tactical loop (`0xA5`-`0xB2`, `loc_107BC`) stay palette-driven by the stage 0 rule.
- Sector overview (view mode 0, `loc_23A80`-`loc_2446F`, 4 x 3 mini tiles) and the portrait strip `loc_320A0`: mini tiles stay palette unless mini-tile art is supplied.

Test: combat save at 1x and at several zoom levels (keys 107 and 109), Tab for the wide and full views, the sector overview (Insert), a shot with the tracer on, a grenade or explosion, scrolling; mode 0 and mode 1 captures. Tile art for one tile set is needed for the test; none exists in true colour (only the conversion scripts that rebuild the 256-colour sheets).

What could break: map redraw speed (the zoom-out path was tuned: about 315 redraws per second at 1x after `patch-zoomfix.ps1`; measure with `JA_ZOOM_STATS=1`), the `drawn_over` test of `zoom_view` (it compares 8-bit bytes and stays valid), bullets and tracer (colour from the bullet's palette index; unchanged), the map editor of the other session if it reads tile sheets (`host-maps.c`; not checked).

### Stage 5: animations and clean-up

FLIC output (`loc_5B0FC`, `loc_5B16C`, `loc_5B1C4`) writes "no match" (or true-colour frames from PNG per frame, if ever wanted); the title effects `loc_66B18` and `loc_66BE4` and the script player `loc_5D2D4` stay palette effects and invalidate after their page copies. Remove the stage 1 fade-out remedy once every writer keeps the twin. Test: intro, title, end-of-day animations, face animations, a death scene.

## 5. Asset pipeline

Editor (`editor\app`):

- `pictures.js` reduces every imported picture to the palette (`quantize`, with the same colour weights as `HostModsNearestColour` in the host) and writes the reduced result as an RGBA PNG (`toPng`). For true colour the editor would save the imported picture unreduced (after the crop to the required size in `fileToRgba`) and show two previews: true colour, and the palette version that the 8-bit plane and the palette effects will use. The host already reduces any PNG itself (`host-mods-pictures.c`, `host-mods-data.c`), so the game keeps working with either kind of file.
- Sizes stay fixed (item pictures 42, 30 or 16 x 16; portraits 148 x 69 or 56 x 50; small faces 28 x 29), because the game still draws at 320 x 200. Larger art needs the resolution extension (decision 2).
- The alpha rule for item pictures (below 64 see-through, 64-199 shadow, drawn by the editor as black at alpha 110) stays for the 8-bit plane. Whether soft edges blend in true colour is decision 6.
- `map-editor.js`, `map-preview.js` and the other map files are not affected until stage 4, and then only if the map editor shows tiles from art that changes.

Tools (`editor\tools`): the Deadly Games extractors (`extract-dg-faces.mjs`, `extract-dg-micky.mjs`, `extract.mjs`) copy 256-colour art and should keep writing indexed PNGs; nothing gains from changing them.

`game\data`, what could be full colour:

- `pictures\<n>.png` (stage 1), `portraits\<id>.png` and `<id>-face.png` (stage 2): today 32-bit PNGs that already hold palette colours (checked: `118.png`, `67.png`, `67-face.png` are 32bpp ARGB), so they keep working unchanged and can be replaced by full-colour versions.
- `menu\sky.png` (stage 3): today an 8-bit indexed PNG; `host-menu.c` accepts only indexed PNGs, so a full-colour sky needs the stage 3 change.
- Override pictures for original PCX entries (stage 3), a new folder.
- Micky's `portrait.png` and `panel.png` could be replaced by full-colour art once his screen exists.

What must stay palette-based:

- `portraits\<merc>-talk.png` face strips: `host-mods-faces.c` keeps their colour numbers exactly and packs them into `DAT\MFX.DAT`; the game draws them with the tactical screen's colours. They could get a twin through the stage 2 PCX hook later, but there is no full-colour source for them.
- `menu\labels.png` (the menu's sprite sheet; works by index, highlight by sheet half).
- Micky's button sheet and other pieces drawn by colour number (`graphics.json` says so explicitly).
- Fonts (colours chosen at draw time through remap table 0), figures on the map (clothing through remap tables), FLIC animations, anything in a cycling range, and the colour keys 0, 23, 24 and 28 in every 8-bit picture.

## 6. Decisions before work starts

1. **Route: twin plane (route A)?** Suggested answer: yes. It is the only route that follows pictures through the off-screen buffers, it matches the earlier choice of changing the game's routines, and it can be stopped after any stage with a working game.
2. **True colour only, or also finer resolution later?** Suggested answer: true colour at 320 x 200 now. More twin pixels per game pixel (sharper art) touches every converted routine a second time; treat it as a later project together with the deferred native widescreen, but keep twin addressing behind one host function so the layout can change.
3. **Which pictures first?** Suggested answer: added item pictures (stage 1), then added portraits and faces (stage 2), because both already exist as PNG files and their loaders are host code.
4. **Where does full-colour art live?** Suggested answer: in the same files as now (`pictures\<n>.png`, `portraits\<id>.png`); the host reduces them for the 8-bit plane, so one file serves both. Overrides of original pictures in a new folder named after archive and entry, for example `game\data\art\<archive>\<entry>.png`.
5. **Should the editor keep imported pictures unreduced?** Suggested answer: yes, with both previews side by side, from stage 1 on.
6. **Soft edges and shadows?** Suggested answer: keep the three-level rule (see-through, shadow, opaque) for the 8-bit plane; from stage 3, let the twin blend partial alpha with what is under it.
7. **Screens with heavy colour cycling (sunset, sunrise)?** Suggested answer: leave them palette-based; true-colour art there would stop moving.
8. **A switch to turn it off?** Suggested answer: yes, `"trueColour"` in `settings.json` (default on once stage 1 works), and a debug view of valid twin pixels for testing.
9. **Coordination with the other session.** Suggested answer: all new code in `host-colour.c` and `patch-colour*.ps1`; `host.c`, `host-zoom.c` and `host-menu.c` get short, marked edits; re-read them right before each edit, as the hand-over note asks.
10. **Figures on the map in true colour?** Suggested answer: not in this plan; their clothing colours come from remap tables and need a recolouring design first.
