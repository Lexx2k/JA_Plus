# Deadly Games map editor reference

The local GOG installation contains the Scenario Editor in `DG.EXE`, version 1.13z, SHA-256 `59ec56e96b6a3013a3a8ef619c91db81bc486adcaa44b4812fc0af582c5677da`. REA identified the DOS MZ executable. The configured Windows REA providers could not open its 32-bit protected-mode LE payload for disassembly. The code findings below come from its relocated SR listing under `temp/dg-listing/` and checks against the shipped scenario files. The original manual supplies the UI behavior. [Sir-tech Strategic and Tactical Manual, printed pp. 29–40](https://manuals.plus/m/41a8947903ca78dd3b46b868d5396a758ce16eebbf4d245c2ff02c5ab74ba335.pdf#page=36)

## Editing workflow

| Operation | Deadly Games behavior |
| --- | --- |
| Open and save | Select an existing scenario, or start with an empty map. Editing and saving happen in the same screen. The original save dialog checks for missing scenario ingredients. |
| View | F7 switches between the close-up and sector overview. The roof toggle reveals interiors for editing. The tile-set controls are F8 and F9, and Alt+T displays the current set. |
| Palette | Select a brush in the palette, then click the map to place it. Tab or right-click on the palette advances its category. Shift+Tab or Shift+right-click goes back. |
| Terrain and water | Paint terrain or water tile by tile. Right-click with a terrain brush to fill an enclosed area after confirmation. Water has distinct shore and depth tools. |
| Trees and erasing | Place single trees or Alt+drag to fill a rectangle. The density prompt accepts 1–9, with 0 placing a solid block. The eraser and context-sensitive right-click remove objects. Area deletion asks for confirmation. |
| Buildings | Drag a rectangle to generate a building. Wall brushes add internal or external walls. Doors and windows use wall tiles and roofs require an appropriate floor. Locked doors and crates carry additional properties. |
| Scenario entities | Place items, player troops, enemies, civilians, group starts, patrol points, and objectives. These controls edit Deadly Games mission data. |

These behaviors are described in the manual. The executable independently contains controls for undo, loading, saving, view mode, roofs, tile set, scenario details, mission filter, smoothing, area editing, checks, random placement, erasing and shadow display. The option labels start at `loc_10BC25`. The editor initialization opens `DAT\EDIT.DAT` near `loc_6F9A6`. Load and save screen construction reference their own panels near `loc_AA1B8` and `loc_AA831`. Area clearing uses a separate confirmation path near `loc_70D8C`.

In the detailed preview, `loc_1B9C8` draws the **D** string at `loc_1182E5` for full deep-water IDs starting at 154. The next branch draws the **M** string at `loc_1182FF` for medium-water IDs 151–153. The shallow-water tiles get no letter. The preview then draws the small world-item sprite from the item picture table at `loc_1BB68`, including items that are hidden during play. JA1 uses the corresponding 16 × 14 compiled icon programs from `DAT\SINV.DAT`, which the Metavira editor now decodes with the active tile palette.

### Terrain painting

The DG ground brush passes through `loc_6B088` and `loc_72F80` to `loc_70F70`. It chooses by ground class. Class 1 rolls one of the four ordinary grass tiles. Class 3 goes through the building floor code. The remaining classes share an edge selector. The eight-neighbor test at `loc_720B4` indexes `loc_10A7EC`, whose 256 values depend only on north, east, south and west. Adding the offset from `loc_10A9E3` yields the tile for a dirt track, ground cover or bank.

The four matching-material routines at `loc_7116C` through `loc_71430` and the four different-material routines at `loc_71504` through `loc_7166C` adjust east, west, north and south in order. The second group closes exposed edges when replacing an existing material. Water uses normalized shapes at `loc_71868` and resolves temporary interior tiles at `loc_71FB4`. The connected fill at `loc_71C68` applies the same brush within each span.

JA+ uses those tables in `editor/app/map-water.js` for Smart paint and the Water tool. JA+ bridges diagonal drags with an extra adjoining cell to keep single-tile tracks connected. The three water swatches also select interior depth. Floor painting stays separate from room generation. The dedicated Water tool retains its own brush size and Smooth banks setting.

The local reference checks compared the 157 ground classes in JA1 and DG, 1,536 land center selections, 3,744 land neighbor changes and 1,248 water neighbor changes against the relocated tables. These are table comparisons. The desktop checks used a simulated save. Run `node editor/tools/test-map-terrain.mjs` for portable regression tests.

### Removing doors and windows

In the close-up map view DG tests the right mouse button at `loc_6ED83`. A short right-click reaches `loc_6EFD2` and calls `loc_7D2B0` after checking for other entities. Its jump table at `loc_7D18C` restores plain wall IDs 56, 57, 87 or 88, including the companion cell on paired openings. The eraser also reaches this routine via `loc_70874` and `loc_70700`. Left-clicking with an opening brush runs the placement code at `loc_7C65C` again.

JA+ limits right-click removal to the matching Door or Window brush. Shift + right-click always opens the context menu so a door's lock and key remain accessible.

### Locked door markers

The DG editor loader at `loc_B383C` decodes `icon%d.pcc` from `DAT\EDIT.DAT` into a sheet with a 320-byte row pitch. The map renderer at `loc_1C950` checks the door's lock state and draws a 14 × 15 sprite. It uses sheet offset `0x21AA` or `0x0EEA` according to the sign of the lock value, with palette index zero transparent. All four icon sheets contain the same two sprites.

The Metavira editor reads those original pixels from the local DG installation configured by `JA_DG_INSTALL`. It uses the first sprite for JA1 door keys and the second for padlock keys. The marker follows the saved lock cell and the DG offset of 12 pixels up and four pixels sideways according to door orientation. Open doors, zero codes, and records whose terrain no longer contains a door are skipped. A generic lock symbol covers installations without the DG sheet.

The desktop check used both lock variants on stock Sector 2. It verified the original sprite dimensions, roof-layer visibility, immediate removal on unlock, undo, redo, and save and reload through an isolated data folder. Logs are under `temp/dg-door-icon/`.

## Building generator

The selection describes the floor. Deadly Games rejects a width or height of one at `loc_6D2F6` and provides wall space one cell to the north and west. The floor stamp at `loc_82AC8` selects a variant only for cells that are not already floor, clears class-6 vegetation from the new floor and its immediate neighbors through `loc_6DAE0`, and projects the roof northwest. The release path reaches `loc_7EE50`, validates the boundary with `loc_83288`, and walks the eight-neighbor floor contour at `loc_7EF5C`. The writer at `loc_7D908` selects wall caps and calls the shading routine at `loc_7AA58`.

DG uses wall classes 7 and 8 for outside and inside faces of a single wall set. At `loc_7D908` the writer queries the eight surrounding floor tiles through `loc_720B4`. Both jump tables (`loc_7D508` and `loc_7D708`) pick the same facing for a given floor pattern. The writer shifts the ordinary wall ID by 31 when the face changes and picks the cap from the corresponding table at `loc_10AA9C` or `loc_10AABB`. A turn can also change the vertical tile just above it.

The floor pass clears a wall on the painted cell at `loc_7A404` and adjusts neighbors through `loc_7AF88` and `loc_7B9F8`. During the contour walk, `loc_7DFBC` first tries to reuse the existing wall via `loc_7E038`. JA+ limits recalculation to vertices touching new floor and the trim above them. This preserves existing T-junctions, doors and windows elsewhere in the house.

The standalone check under `temp/dg-building-analysis/` compared the translated Building boundary and wall writer with `editor/app/map-generator.js`. All 81 isolated rectangles with widths and heights from two to ten matched the reference wall, accessory and shade writes. The projected roof also matched the 48 roof cells of the checked stock JA1 sector 60 structure when the existing roof variants and its class-19 family were used. General roof reclassification remains outside this verified set.

The extension check in `temp/editor-layout-qa/compare-extension.cjs` ran 864 rectangles around a 7 × 7 room against the isolated DG floor-neighbor and wall routines. It used simulated map reads and writes, including the shade destination, and omitted the roof pass. Wall, cap and shade bytes agreed in 734 cases. In 129 cases JA+ turned a retained partition inward and cleared the exterior shadow on its new floor. In one two-column extension across a corner the reference added a second corner at (9,10) below the join. JA+ keeps the existing straight wall there. This comparison covers rectangular extensions only.

The Sector 17 desktop check extended the west wing, added a second room below it and compared the original house with the edited cells. The window, locked door, light fixtures on unaffected walls and interior junctions survived.

DG temporarily converts openings to backing walls at `loc_7AF24` and `loc_7D2B0` and attempts to restore matching features at `loc_7C65C`. In the Sector 17 east extension from (24,20) to (29,25) the isolated routines replace the window at (23,19) and (23,20) where the new wall turns. JA+ draws a continuous T-junction into the retained partition. Starting one row higher leaves space for the whole window and its inside face.

On the south extension from (33,36) to (49,41) the isolated DG writer left exterior door art. JA+ uses the inside frame and door IDs 91 and 93 with cap 74, keeping the hinge at (40,35). The desktop test verified preview, undo, redo and all seven lock markers in the simulated save. JA+ rejects a stroke that would split or remove an existing doorway. Run `node editor/tools/test-map-styles.mjs` for the self-contained geometry, trim, opening, palette and preview regression tests.

The separate Wall brush uses the eight-neighbor dispatcher at `loc_744E4`. The editor applies the traced wall, cap and shade changes for a single click on clear ground surrounded by zero, one or two uncapped ordinary wall tiles. A click on empty ground stamps two capped endpoints. Supported nearby structures can trigger diagonal joins, change adjoining wall variants or leave the cell untouched. The isolated check matched all 23,781 cases over the 29 supported ordinary IDs, using the original dispatcher, wall and shade writers. More complex surroundings, doors, roofs, erasing and drag strokes currently use the regular Metavira brush behavior.

### Removing rooms

The DG rectangle command at `loc_6F1DB` calls `loc_84108`, checks for floor through `loc_84258` and asks for confirmation. The loop at `loc_8419B` clears the selected building cells. The ground pass at `loc_83550` goes through `loc_834AC` and `loc_70F70` to replace class-3 floor with ordinary ground IDs 1–4. The roof is offset northwest. Cleanup at `loc_731F4` reaches `loc_83E68`, which traces the surviving floor with `loc_7EF5C` and the same wall writer used for construction.

In isolated DG wall tests, an exposed horizontal window changed from 129 to 127. Some paired doors and vertical windows became plain walls. These tests omit the full editor cleanup and roof pass. JA+ preserves an opening when both halves fit the surviving wall. It turns the frame, trim and opening together, retains the hinge and lock, and clears the lock only when the entire doorway goes away. A new corner can replace a window but cannot split a doorway. JA+ keeps furnishings and uses the live preview, Esc and Undo in place of DG's confirmation prompt.

The add-and-remove check restored the original walls, trim, roofs and shades in 288 rectangular extensions across all four sides. The Sector 17 desktop check exposed the east window at (23,20) and the locked south door at (40,35) again. It also checked cancellation, undo, redo and removal of the doorway and its own lock. The test used an in-memory save.

## File formats

All 45 installed Deadly Games `.SCN` files have the same length and passed the checksum test below. The layout is bound to this build and its tiles.

| Offset | Deadly Games 1.13z |
| --- | --- |
| `0x0000–0x1901` | 6,402 bytes preceding terrain, containing scenario data and objects. |
| `0x1902–0x6EC1` | 3,136 cells of seven bytes in descending grid order. In `loc_39BE4`, the bytes map to offsets `[0, 1, 2, 3, 6, 4, 7]` of a 12-byte runtime cell. |
| `0x6EC2` | Tile-set number, 0–17. |
| `0x6EC3–0x6EC6` | Little-endian CRC register for every preceding byte. It uses reflected polynomial `0xEDB88320`, seed `0xFFFFFFFF`, and no final XOR. |

The JA1 Metavira terrain loader at `loc_2A9FC` instead seeks `0x3D41 * sectorIndex` in `DAT\TERRAIN.DAT`. It reads 3,136 five-byte cells in descending grid order, then a tile-set byte. The map uses a 56 × 56 grid. DG placements, mission records, and tiles belong to a separate format. A DG scenario requires its own importer, tile assets, and compatibility rules before it can be used in Metavira.

## Enemy inventory and drops

The scenario editor's palette resolves roster entries to actor IDs through the current palette table at `loc_700E2`. The NPC-info path near `loc_BA121` resolves the chosen row through the same table, checks the actor range and placement, and passes the actor to the panel renderer at `loc_B8388`. This provides a direct inventory path from the roster entry without locating the soldier on the tactical map. Metavira's **Enemies** panel lists the eight native slots for either roster variant, including reserve slots.

In Deadly Games, open the enemy information panel and choose **Inv.**. The panel has a main hand, a secondary hand and two drop slots. Click **Select** beneath a slot, then choose an item from the palette. The hands supply the enemy's combat gear. The drop slots supply loot. The enemy can also use the drop slots as ammunition for a mortar or grenade launcher, in which case only the second authored drop slot can spill its contents. The civilian panel uses the same workflow. [Sir-tech Strategic and Tactical Manual, printed p. 35](https://manuals.plus/m/41a8947903ca78dd3b46b868d5396a758ce16eebbf4d245c2ff02c5ab74ba335.pdf#page=42)

The scenario serializer `loc_6BB6C` and loader `loc_6C0E8` use a `0x520`-byte header, eight 19-byte actor records and then 32 editable NPC records of 134 bytes each. For NPC index 8–39, the record starts at `0x5B8 + (index - 8) * 134`. Its four 13-byte objects start at offsets `0x32`, `0x3F`, `0x4C` and `0x59`, respectively. Each starts with the item ID. Zero means empty. The scenario loader copies these objects to actor offsets `0x00`, `0x0D`, `0x5B` and `0x68`. A read of all 45 installed scenarios found 416 main-hand items, 231 secondary-hand items, 253 first drops and 83 second drops. For example, NPC index 16 in `COMBO_01.SCN` has main-hand item 4, secondary-hand item 35 and first drop item 35.

The Deadly Games death handler at `loc_4BEDA` checks the hands for item IDs 19 and 20, the grenade launcher and mortar. It spills slots 8–11 if either weapon is present and slots 7–11 otherwise. The two authored drops occupy slots 7 and 8. In JA1, the original XRA actors instead have 12-byte inventory objects. The JA1 death handler at `loc_3ABAC` spills actual inventory slots 7–11 (`+0x54`, `+0x60`, `+0x6C`, `+0x78`, `+0x84`) for hostile slots 40–47. Equipment use and consumption can change the contents before death.

The shipped mortar carrier is Gilmore, NPC index 16 in `COMBO_05.SCN`, titled **Coop/single: The long way**. He carries his mortar in the secondary hand, a shell in Drop 1, and nothing in Drop 2. The same inventory scan found nine launcher carriers, each with at least one compatible grenade in a drop slot. All ten special weapons start with no attached projectile.

The AI planner at `loc_9AC00` looks in slots 7 and 8 for grenade IDs 34–37 or mortar shell 32. If neither matches, it leaves the special attack unavailable. At `loc_9607B`, the dispatch code calls `loc_95DC0`, which attaches one projectile, consumes the single shell or decrements the grenade stack, then passes control to the attack. Gilmore therefore has one mortar shot. Drop 1 is skipped at death for these weapon carriers. A shell in Drop 2 can be used for another shot or dropped if it remains.

Conventional firearms start with the rounds in the scenario item record. The loaded check rejects zero rounds. The ordinary AI firing path bypasses the manual ammo decrement at `loc_62424`. This matches the JA1 distinction between a starting magazine and expendable special projectiles.

## Traps

Deadly Games stores a trap level at byte `+8` in its 13-byte object record and uses distinct objects for panic bombs and linked triggers. It can trap other items and run the disarm prompt when they are picked up. JA1 uses 12-byte records. It has native mine detection and item visibility, which the Metavira editor exposes where supported. The Deadly Games panic-bomb and pickup-trap settings have no corresponding JA1 fields or dispatcher.

DG lists **Bomb 1**, **Bomb 2**, **Panic Bomb** and the matching triggers in the item palette (`loc_10BD27`). The world-item draw at `loc_1BB68` uses SINV picture 73 for charges and 62 for switches. Its hidden-item indication uses the `ICON1.PCC` region at `0x0E9D` (`loc_1BB9F`). JA Plus reads those original editor sprites from the local installation and assigns the role and link through the sector item panel. The separate **Enemy Trigger** at `loc_21C76` sends event `0x8A`, directs active groups to the trigger tile via `loc_9BC14`, and processes nearby matching markers. It is distinct from the three player-operated blast links.

## Patrol controls

The NPC Info panel uses `NPCINFO.PCC` and the seven order strings at `loc_10AEC0`. **On Guard** searches two tiles around the home position (`loc_97FFE`). The waypoint brush at `loc_B3670` requires **Point Patrol**, rejects duplicate tiles and skipped point numbers, and stores the points in order. The map draw branch at `loc_1C2AD` overlays the point number on a 10 × 8 panel patch. JA Plus uses the original panel art for facing, orders, and numbered markers when a local DG installation is available.

## How JA1 sap trees affect the campaign

| Value | Engine meaning and source |
| --- | --- |
| Terrain cell byte 1, `0x36` | Live sap tree. JA1 `loc_236D0` tests this exact structure ID. Tactical placement at `loc_2F413` walks these cells and places up to three tappers around each eligible tree from the sector's allocated workers. |
| Terrain cell byte 1, `0x35` | Diseased tree. Campaign events assign disease and apply the tactical state during sector loading around `loc_2F2A7`. Destruction around `loc_173B4` reduces the total tree count for both healthy and diseased trees, and also reduces the disease count for a diseased tree. |
| `DAT\JAGGED.DAT`, `0x40 + 2 * (sector - 1)` | New-campaign total trees. The next byte is the sector flag byte. The load at `loc_371BC` copies these to fields +6 and +0 of each nine-byte sector record at `loc_22979C`. |
| Sector record fields +3, +7 and +8 | Allocated individual tappers, safe tapping-crew capacity and currently diseased trees, respectively. The new-game initialization clears the table before reading the total and flags. The data file provides neither initial worker assignments nor an initial disease count. |
| Save sector records | The 60 nine-byte records are read and written starting at byte `0x2534` by `loc_4E964` and `loc_4EBC8`. An existing campaign restores its recorded tree totals, assignments, and disease state. |

The island control screen adds or removes a crew of three tappers at a time. `loc_41E1C` limits safe crews to the smaller of healthy trees or total trees multiplied by 25% for each safe side of the sector, rounded down. A friendly adjacent sector, an exterior side, or the corresponding impassable border flag counts as safe. An owned sector must also be linked. Production at `loc_50EA8` sums crews active at healthy trees and caps them at the refinery's capacity. Income at `loc_51178` multiplies that number by the current value per crew.

The shipped `TERRAIN.DAT` has no diseased cells. Healthy-tree counts match the unmodified campaign totals in 56 of 60 sectors. The four stock discrepancies are shown below. Catalogued trees and tactical trees are independently authored values on disk. Applying the change in healthy-tree count to the original catalogued value preserves these offsets. If that delta would require a count outside the byte range, it needs a deliberate authoring decision. A new campaign reads the edited totals. Existing campaign saves retain their older state. Visited sectors can also carry changed terrain and item state in `sec%02d.tmp`. `loc_2F800` writes these overlays and `loc_2BCF0` reads them. Named save packing and restoration at `loc_4E740` and `loc_4E840` carry the overlays with the campaign.

| Sector | Campaign total | Live tree cells |
| --- | ---: | ---: |
| 23 | 2 | 0 |
| 26 | 6 | 7 |
| 43 | 1 | 2 |
| 53 | 2 | 0 |

## Native override verification

The muted test ran the same Windows executable twice with independent fresh save folders. The changed run loaded a Sector 60 override with one additional healthy sap tree at tile X 37, Y 37, using zero-based coordinates. The stock run had no override. Both reached the playable sector, opened the tactical overview, and exited normally. The island screen showed 2/4 trees in the stock run and 2/5 with the override. The corresponding `DAY.SAV` byte at `0x274D` changed from four to five while the adjacent sector fields matched.

The fixtures, logs and screenshots are under `temp/native-map-override-trial/`. The main traces are `run-stock-200320-1.log` and `run-200156-1.log`. The captures are `capture-stock-200320-6.png` and `capture-200156-6.png`. The x86 unit probe in `unit.log` compares the complete tactical read against the fixture and checks that the strategic splice changes only the intended tree-total byte. The native runs used build SHA-256 `119EBB5C3B534AB98F57163BB9E1F422EE308FC6AFCE98B0E9AFC0A9B5D3F4C6`.

The player anchor was tested separately with two muted native runs on fresh profiles and identical sector 60 terrain. Three tactical samples each read the deployed mercenary's live grid index from `loc_FAA6A`. The stock and override runs placed the mercenary at their respective anchors, tile 975 (23, 17) and tile 2040 (24, 36), using zero-based coordinates. Both runs exited normally. The memory samples, captures and logs are under `temp/native-anchor-trial/stock/` and `temp/native-anchor-trial/changed/`. The copied host SHA-256 was `E7ADEFE427110BFF2BC9C2556570EC6D67663D47C68E6B335D74021B0B2641DD`.
