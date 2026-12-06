# Leaving the sector: the travel arrow at the screen edge

The first game lets the team leave a sector by dragging: you hold the left button on the map and drag more than 16 pixels towards an edge. That drag often triggered by accident. JA Plus removes it. Instead, when you push the mouse pointer against the edge of the screen at a sector border, the game's own travel arrow appears in the map against that edge, and a left click leaves the sector. The red mouse pointer stays visible at the screen edge, so you can always see where it is. The travel rules are the game's own, unchanged.

Code: `source/patches/patch-edge-travel.ps1` (listing) and the edge-travel section at the end of `source/host/host-zoom.c` (hooks `HookEdgeTravel`, `HookEdgeTravelOverlay`). `host-mods-group.c` no longer gives the old drag priority over the selection band.

Traced 2026-11-30 in the recompiled JA1 listing (`temp/out/seg01.inc`). C = confirmed by reading the code, L = likely, U = unverified. Directions are the game's pointer shapes: 0xA north, 0xB east, 0xC south, 0xD west.

## How the first game did it

- **The drag (C).** `loc_1D9B8` is the map pointer handler. The main loop calls it on every pass while the pointer is inside the map rectangle (`loc_14243`). When the left button is down on a tile that is not one of our mercs, it calls `loc_1CFEC`. That routine loops until the button is released, comparing the pointer (`loc_229D00`/`loc_229D04`) with the press position (`si`/`di`). If the pointer is more than 16 pixels up, right, down or left of the press (`loc_1D0DE` .. `loc_1D156`), it sets the shape `loc_284F1D` to 0xA, 0xB, 0xC or 0xD. It keeps that arrow only if `loc_30FA0(merc, direction)` returns nonzero; otherwise it shows the "no" pointer 0xA1. The test is skipped while `loc_92DE0` is set, or after both buttons (ALL-MOVE, `[esp+4]`).
- **The release (C).** At `loc_1D1D3`, if an arrow was up, the game calls `loc_31344(merc, direction)`:
  - 1: `loc_315DC(merc)` moves the team to the next sector.
  - 0: the message "Can't traverse here!" (`loc_99F4B`, through `loc_27D24`).
  - -1: nothing more; a merc has already said why.
- **`loc_30FA0(merc, direction)`: the selected merc (C).** The tile number is `[merc+0x112] >> 16`, the map is 56 x 56 tiles, and the sector `loc_22A039` is numbered 0-59 on a 10 x 6 map. The merc must be within 5 tiles of that border, and a neighbouring sector must exist on that side:

  | Direction | Merc's position | Sector condition (neighbour exists) |
  |---|---|---|
  | north | tile row 5 or less (tile up to 0x118) | sector 10 or more |
  | east | column 51 or more | sector % 10 is not 9 |
  | south | row 51 or more (tile 0xB28 and up) | sector below 50 |
  | west | column 5 or less | sector % 10 is not 0 |

  The test also fails in the map views when `loc_1FC34` (the soldier is on screen) returns 0.
- **`loc_31344(merc, direction)`: the whole team (C).** It first calls `loc_311D8(merc slot)`, which checks every other merc of the team (slots 0-7) who is active (`+0x182`), alive (`+0x183` > 0) and in the sector (`+0x138`):
  - Life below 15 means unconscious: a remark through `loc_299B8`, and the check fails.
  - More than 7 tiles from the selected merc (`loc_15A24`): a remark, and the check fails.
  - Busy (`+0x17E` == 8) or `loc_22A486` > 0: the message `loc_993B7`, and the check fails.

  Only the whole team travels (L: `loc_315DC` takes everyone who passed). Next, `loc_310D0` looks for a walkable entry tile on that border (`loc_23538`). That tile must be within 5 tiles of the merc, or the result is 0. In turn-based combat (`loc_92DCB`), an enemy with `[+0xFAAFA] >> 24` below 5 (L: an enemy close by) blocks the move: the merc speaks a remark (`loc_15910`, text `loc_9870F`) and the result is -1. On success it notes the destination in `loc_22A472` (sector), `loc_22A474` (entry tile) and `loc_22A47A` (side), and returns 1.
- **Scroll limits (C).** `loc_24830` clamps the scroll position: `loc_229CF8` stays in 0 .. 0x380 minus the view width (`loc_229CBC`), and `loc_229CFC` stays in 0 .. 0x310 minus the view height (`loc_229CC0`).
- **The map pointer (C).** `loc_15E8C(tile)` draws the bracket picture `loc_93E78` and then the shape's picture. The pictures are drawing programs in the table `loc_A92BC`. They are drawn at the tile's top left in the map picture, through `loc_52DC8`. `loc_1D8B8(0)` clears the pointer: no tile (0xC41), no path. When the game clears the pointer, it also zeroes `loc_22A47C`/`loc_22A47E` (`loc_1432F`).

## What JA Plus does

- **No drag to travel (C).** After `HookGroupDrag` in `loc_1CFEC`, a jump to `loc_1D1D3` skips the direction test. Outside turn-based combat a drag draws the selection band. In combat a drag ends in the ordinary move order, as a short drag always did.
- **The arrow (C).** `HookEdgeTravel` sits at `loc_14201`, in the tactical loop before the pointer is passed to the map handler `loc_1D9B8` or to the panels. It runs on every pass, wherever the pointer is. It shows the arrow only when all of the following hold:
  1. The view mode is 0-3: a map view or the sector overview. The overview shows the whole sector, so condition 4 does not apply there; its arrow is drawn after the overview picture is put into the frame (`loc_2446A`, next to the selection band).
  2. `loc_92DE0` is 0 and the right button is not held.
  3. The pointer is on the outermost pixel of the screen on that side, by the pointer limits `loc_337CC4` (left), `loc_337CC8` (right), `loc_337CCC` (top) and `loc_337CD0` (bottom). These pixels lie on the portraits and bars around the map, never on the map itself. One pixel inwards, nothing changes. The selected merc is the one `loc_1D9B8` takes: `loc_100958[loc_284F11]`.
  4. The view cannot scroll further that way, by `loc_24830`'s limits. The game's own edge scrolling (the pointer at the top or bottom of the screen, at `loc_14459`) runs first, so pushing against the edge scrolls the view to its limit and then shows the arrow.
  5. `loc_30FA0(merc, direction)` returns nonzero. This includes the game's rule that the merc must be in view.
  6. `loc_31344(merc, direction)` returns 1. For this test the host sets `guest_travel_quiet`, so its remarks and messages are skipped: the three `loc_299B8` calls and the `loc_27D24` call in `loc_311D8`, and the `loc_15910` call in `loc_31344` go through the `travel_quiet_*` wrappers. The host then restores the destination words it wrote.

  At a corner the first direction that passes wins, in the order north, east, south, west. While the arrow is up, the rest of the pass skips to `loc_14459`, so the map pointer and the panel under the pointer do nothing. If the map's tile pointer was still up (the pointer jumped from the map to the edge in one pass), it is cleared as the game clears it when the pointer leaves the map (`loc_1432F`).
- **The click (C).** A left click while the arrow is up waits for the release (`loc_67C54`) and then does what the old release did: `loc_31344`, then `loc_315DC` or the message.
- **Drawing (C).** `HookEdgeTravelOverlay` runs in the tactical redraw after the map is in the frame (after `group_overlay`). It draws the direction's picture from `loc_A92BC` unscaled into the frame, in a 16 x 14 box against that side of the shown map picture (zoomed out, the scaled picture inside the map rectangle), at the pointer's position along it. The arrow therefore stays inside the map: it is never drawn over the portraits or panels, and it keeps its full size when zoomed out. The red mouse pointer stays on at the screen edge beside it (`loc_673AC`). The overlay draws only while the pointer is where the arrow was made for. When the pointer leaves the edge, the hook asks for a redraw (`loc_284F14`) and the arrow is gone.
- **Zoomed out (C).** At the furthest zoom level the whole sector width is shown, so the view is at its left and right limits at once. If the merc is not within 5 tiles of that border, `loc_30FA0` refuses and no arrow appears.
- **Not changed (C).** The overview's drag never travelled in JA Plus (patch-group). The failure remarks no longer appear, because no arrow appears when the team cannot go.
- **Trace.** With `JA_TRAVEL_LOG` set, every pass with the pointer at a screen edge goes to the log: pointer limits, pointer, scroll position, view size, and the answers of `loc_30FA0` and `loc_31344`.

## Checked (2026-11-30, screen edge)

Hidden, muted run of `source/tests/saves/combat-1` (sector 58 in the code, shown as 59; Jimmy at tile 557, row 9, column 53) with scripted pointer events and window captures:

- **Pointer at the top of the screen:** the view scrolls up to its limit (scroll y 154 to 0). North is refused there (merc 0: Jimmy is not near the top border).
- **Pointer at the right screen edge (x = 319), view at its right limit:** merc 1, team 1. The east arrow is drawn in the map against its right edge, at the pointer's height. The red pointer stays visible at the screen edge.
- **One pixel in (x = 318):** no arrow.
- **Right edge near the bottom corner (y = 198):** the east arrow still passes.
- **With Jimmy scrolled out of view:** at the right edge, `loc_30FA0` refuses (the game's rule that the merc must be in view), so no arrow appears.
- **Clicking at the right screen edge:** the team leaves for the next sector (59, shown as 60).

- **Sector overview (Page Down):** at the right screen edge the east arrow is drawn against the right edge of the overview; one pixel in, none; a click leaves for the next sector.

## Checked earlier (2026-11-30, map edge, superseded)

Hidden, muted runs of `source/tests/saves/combat-1` (sector 58 in the code, shown as 59; Jimmy at tile 557, row 9, column 53) with scripted pointer events and frame captures:

- **Right edge, view scrolled fully right:** the arrow appears inside the map (merc 1, team 1). At x = 270 the normal tile pointer is back. With the pointer on a portrait the arrow is gone.
- **One scroll step left of the limit:** at the right edge, no arrow; the edge test runs 0 times.
- **Clicking the arrow:** the team leaves for the next sector (59, shown as 60).
- **Dragging from the map to the right edge and releasing:** no travel. The sector stays the same, and afterwards the arrow shows normally at the edge.
- **Furthest zoom level:** right edge, a full-size arrow inside the map. The bottom-right corner gives the east arrow above the bottom panel. Left edge: no arrow (merc 0).
- **Jimmy walked north to row 3:** at the top and right edges the merc qualifies but the team does not (`loc_31344` -1). No arrow appears, and no remark.
- **Regression scenarios** `combat`, `combat-turns` and `combat-fight` give frames identical to the staged `game/japlus.exe`. In `zoom`, frames 1-17 are identical to a build of `064b09e2` (main before this change). The last frames (18-19 and their window captures, the options screen and after Escape) differ between two runs of the same exe too, so that difference is run-to-run noise.
