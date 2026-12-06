# Show Through

Written 2026-12-01. A new display setting: mercs and seen enemies that scenery covers (tree tops, roofs, walls, tall objects drawn over them) shine through it at half strength, blended in true colour. The original game has nothing like it: its manual offers only the Wide / Normal / Sector views, the automap and the Shadows switch.

- Settings screen: **Display → Show Through** (on/off). `game\settings.json`: `"showThrough": 0` (default) or `1`. Test switch: `JA_SHOW_THROUGH=1` overrides the file; `JA_SHOW_THROUGH_LOG=1` writes each covered soldier (slot, seen byte, place, covered pixels; at most 40 lines per slot) to `game.log`.
- Code: `source\host\host-show-through.c` (logic), `source\patches\patch-show-through.ps1` (four `HOST_HOOK` lines), the blending in `source\host\host-zoom.c` (`paint_map` zoomed out, `tracer_plain` at 1x), the setting in `host-mods-window.c` (`HostShowThroughEnabled`) and `host-options-screen.c`.

Findings are marked **C** (confirmed: read in the listing and seen in a run), **L** (likely: read, not seen in a run) and **U** (unverified).

## How the game draws the map

- **C** The tactical redraw `loc_176C8` draws the map into the map picture (`guest_zoom_pic`, 960 bytes per row since `patch-zoom.ps1`; the view starts at +32,+28) in passes: `loc_169E8` the ground of every tile (ground, low layers, blood, items), `loc_16C48` the multi-tile pieces (tile byte 4), `loc_17028` the soldiers and tall objects, `loc_17098` the overhead layer, `loc_17548` bullets and explosions, `loc_171E8` tile cursor, labels and texts. Then the view goes into the frame (`zoom_copy` at `loc_17B1D`) and the pass ends at `loc_17B22`. The picture is drawn anew on every pass.
- **C** `loc_17028` walks the tiles row by row from the top and calls `loc_16E3C` for each: first the soldier standing on it (tile byte 5, through the actor table `loc_100958`, drawn by `loc_165E8`), then the tile's tall object (byte 1 when its class `loc_108158` is above 6: trees, walls) with the item on it. So a tree on a tile further down covers a soldier further up: this is the covering that Show Through undoes.
- **C** `loc_17098` then draws, per tile, byte 2 pictures 0x40 and up (overhead pieces such as tree tops), the path mark (byte 5 bit 7) and byte 3 pictures above 0x50 while `loc_92DDB` is set (L: roofs). Roofs were not seen in a run: sector 58 of the test save is forest.
- **C** `loc_165E8` (soldier record in `esi`) draws a soldier with one call of the blitter `loc_52425`: arguments dest, source, width, height, dest stride, source stride, colour table, transparent colour (0x18), shade table, shadow colour (0x1C). Opaque pixels go through the colour table, shadow pixels darken the picture through the shade table. The two tables are 256-aligned (the routine puts the pixel into their low byte). The routine changes the stride arguments and counts the height argument down to 0 in place, so they can only be read before the call.
- **C** Enemies (slots 40-47) are drawn only when their byte `+0x9C` is above 0 (seen by the player's side) or the show-all flag `loc_93458` is set, and, while one merc is the viewer (`loc_92DC6` below 64), only when that merc sees them. Slot numbers: 0-7 the team, 8-15 the player's side, 16-39 civilians, 40-47 enemies (`auto-aim-cursor.md`).
- **C** After the sprite, `loc_165E8` may write texts (hit numbers, the merc's name); at 1x they go into the picture (`zoom_text_map` -> `loc_358D0`), zoomed out into the frame after the map.
- **C** The sector overview (view mode 0, `loc_23A80` .. `loc_2446F`) draws no soldier sprites, so Show Through does nothing there.

## What JA Plus adds

1. **`HookShowThroughSoldier`**, before `call loc_52425` in `loc_165E8` (only while `_guest_show_through` is set): every opaque pixel of a merc (slots 0-7) or of a seen enemy (slots 40-47 with `+0x9C` above 0) goes into a soldier layer (picture size) with its colour. The pixels of any other soldier clear the layer (he stands in front); shadow pixels shade the layer colour as the blit shades the picture. It also keeps a copy of the picture around the soldier as the blit will leave it.
2. **`HookShowThroughTexts`** at `loc_1697F` (end of `loc_165E8`): pixels the texts changed since the blit are dropped from the layer, so a name or hit number over a soldier is not taken for scenery.
3. **`HookShowThroughApply`** after `call loc_17098`: every layer pixel where the picture no longer has the soldier's colour was covered by scenery; it is collected as (place, soldier colour, scenery colour). Bullets, effects, cursor and texts come later and are not counted. It reads the setting once per pass (cached; the settings screen has it read again after a change).
4. **`HookShowThroughPublish`** at `loc_17B22`: what the pass collected becomes what the window shows.
5. **The window** (`host-zoom.c`): the game's picture and frame are not changed. At 1x the host draws the frame itself while there is something to blend (as it already did for the bullet tracer) and blends each covered frame pixel half soldier, half scenery. Zoomed out the box filter blends each covered view pixel the same way before averaging. A pixel is blended only while the frame still shows the scenery colour it was covered by (a bullet or the cursor drawn over it later stays); at 1x nothing is blended when fewer than three in four of the pixels still fit (another screen is up). An earlier version put a checkerboard into the 256-colour picture; it was replaced by the true-colour blend at the user's request.

Enemies the game does not draw never reach the layer, and a drawn enemy reaches it only with `+0x9C` above 0, so even the show-all flag or a shared view (`loc_92DC6` = 64) cannot show an unseen enemy through scenery.

## Tests (2026-12-01)

- **C** Setting off: the regression scenarios `combat`, `combat-turns` and `combat-fight` give frames identical to the build before (all 18, 62 and 72). `zoom` is identical in frames 1-17 and 501-517; its last frames after the options screen (19, 518, 519) differ, but they also differ between two runs of the build before, so they are not stable in that scenario.
- **C** Setting on, `combat-fight` and `zoom`: mercs (slots 0, 3, 4) under tree tops show through, at 1x and zoomed out; the game's own frames stay identical to the setting off.
- **C** New scenario `show-through` (save `show-through-1`: `combat-1` with the seen enemy, slot 40, moved from tile (45,16) to (46,19), all position copies in his record: `+0xF4`, `+0x108`, `+0x114`, `+0x124`, `+0x12E` tile, `+0x116`/`+0x126` x, `+0x118`/`+0x128` y). With the setting off he is completely hidden in the tree; with it on, window frames 503-509 show him as a translucent figure, frame 510 zoomed out. Game frames 1-10 are identical on and off.
- **C** In none of the runs did the unseen enemy (slot 41, `+0x9C` = 0) appear in the layer.
- **U** Roofs and walls of buildings (no building in the tested sector), the full view (Page Up / Down was not run with soldiers covered), the SDL and llasm builds (only the Win32 host was built).
