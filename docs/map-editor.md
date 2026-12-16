# Metavira map editing

Open the desktop editor with `editor/Start Editor.cmd`. **Metavira** displays the original 320 × 146 campaign map with all 60 hit regions aligned to its painted grid. Hover to see the sector and map number. Click to edit that sector. In **Map**, the sector selector jumps directly to another campaign map. The **File** menu opens and exports individual JA1 terrain maps and opens the selected sector from a complete JA1 `TERRAIN.DAT` archive.

Choose a tool on the left. Hover over an icon for its name and a short instruction. The active tool is highlighted and named below the map. With the toolbar focused, use **↑** and **↓** to move between tools and **Enter** or **Space** to select one.

The map opens centered between the toolbar and the side panel. Use the mouse wheel to zoom around the pointer or the zoom menu to zoom around the center of the view. Middle-drag to pan with any tool. F7 alternates overview and close-up. F8 and F9 change tilesets.

The top toolbar includes undo, redo, zoom, tileset and grid controls. Toggle ground, structures, objects, roofs and shadows independently.

The editor remembers the last campaign sector, zoom, grid, visible terrain layers, brush, water settings and deployment filters in its local profile. These preferences apply when you reopen **Map** and carry over when you change sectors.

The right sidebar follows the active tool. **Paint**, **Area** and **Fill** show the materials, tile palette and precise **Tile IDs** controls. **Pick** and **Erase** keep the layer selector. **Building**, **Door**, **Water** and **Water depth** show their own settings.

## Painting

Choose a material or tile, enter a tile number, or sample the map with **Pick** or **Pick tile**. Each selects **Paint**. Hover to preview the tile at the outlined cell.

**Smart paint** is on by default for ground. Choose **Road** for a dirt track, a grass swatch for ground cover, or **S**, **M** or **D** for shallow, medium or deep water. Drag to connect tiles and adjust the edges as you go. Paint grass across part of a road or pond to close the ends or redraw the banks. Undo reverses the entire stroke, including changes to neighboring cells.

Alt-drag or choose **Area** to paint a rectangle. **Fill** follows a connected material across its different edge and interior tiles. Turn off **Smart paint** beside **Materials** to stamp an exact tile ID or fill only identical tiles. The editor remembers this setting. Floor tiles and other layers always use exact IDs.

With **Building** active, **Wall faces** shows the inside and outside of the current tileset's walls. The editor picks the face and trim from the surrounding floor. When extending a room, drag across the old wall to open it or stop beside it to keep a partition. Check the join in the live preview with roofs hidden.

Keep the whole doorway in the shared wall. The generator switches the door and frame to the inside face and retains the hinge, lock and open or closed state. A drag that cuts through a doorway is blocked. A window that fits the partition also turns inward. If a new corner needs a window tile, the preview replaces the complete window with a solid join.

**Roof style** defaults to **Auto**, which matches the existing roof when you extend a room. Choosing a specific roof changes the connected building. Tilesets 0 and 8 have only one roof. Switching back to a tileset with more roofs restores your choice.

Water animates in the map, material swatches, tile palette and brush preview. The editor cycles the original palette colors without changing any tile values.

| Brush | Control |
| --- | --- |
| Ground and materials | Pick a swatch from **Materials**, then click or drag. Right-click and choose **Fill connected terrain** to fill matching ground with the selected brush. |
| Wall | Drag a run. The generator fits stock wall pieces and updates neighboring plain walls, caps, and shadows. Use **Erase wall** to drag across a run, or right-click and choose **Erase wall here**. |
| Building | Drag the floor to preview the walls, caps, roof and shade on the visible layers. The north and west walls sit outside the floor as in Deadly Games. A red outline indicates an invalid placement. The status bar explains why. Release to place the preview as one edit or press Esc to cancel. |
| Remove room | Drag over the floor you want to remove, or hold Alt and drag with **Building**. Check the preview, then release to apply or press Esc to cancel. Exposed walls, doors and windows switch back to their outside faces. Removing a whole doorway also removes its lock. |
| Door and Window | Click a straight wall to place an opening. With the matching brush selected, right-click either half to restore the wall. Removing a door also clears its lock. Undo restores both. |
| Water | Choose plain banks or lapping waves in **Water settings**. Drag to paint, Alt-drag for a rectangle, or right-click and choose **Fill connected water area**. |
| Water depth | Paint **Shallow**, **Medium**, or **Deep** over existing full water tiles. As in Deadly Games, **M** marks medium water and **D** marks deep water. Shallow water and banks are unmarked. |
| Sap tree | Paint a healthy native sap tree with its matching shade tile. Start a new campaign to see the updated strategic tree total and worker capacity. |
| Tile palette | With **Smart paint** on, a terrain tile selects its material. Switch it off for exact placement of individual corners, edges and textures. |

**Remove room** replaces floor with ordinary ground and adjusts the roof, trim and shadows. It leaves furnishings in place. If a new wall would cut through a doorway or a piece of furniture, adjust the rectangle. To bring back the original terrain and trees, undo the construction itself.

## Items and deployment

Enemy starts appear as red-shirt soldiers and the player entry anchor appears as a white-shirt soldier. Open **Map markers** to toggle these markers. Choose the roster and start variant under **Enemy roster**. Original tactical item sprites appear on the ground and over occupied crates and containers, including under roofs. The editor uses inventory art if a custom item lacks a tactical icon.

Right-click an empty tile and choose **Place item** to add loose loot. Right-click a crate, container or loose item to choose its contents, units and condition. Select **No item** to empty that slot. Empty crates and bare tiles can take an item while the sector has a free native item slot. Sector 60 has eleven starting supply slots. A full table requires freeing a slot first. The editor distinguishes sector items from conditional mission items when both have a placement at the same tile. Campaign events, ownership and visits can alter live contents.

Right-click a closed crate to edit **Opening difficulty**. Use 0 for unlocked or a value from 1 to 70. With **Door** selected, **Shift + right-click** either half of a closed door to set its lock type and key number. With any other brush, simply right-click the door. **Place matching key** puts a regular key or padlock key with that number on the tile you choose.

Regular sector items also offer **Visibility** with **Hidden**, **Revealed on sight**, and **Visible**. A Flagged Mine has a **Detection** field for the minimum native detection score. The editor still shows the chosen item so it can be edited. Sector 60 supplies and scripted mission items use separate placement rules.

Sectors 1–59 have two native enemy templates for each of eight enemy slots. Each template holds three alternative starting tiles. Right-click a soldier and choose **Move enemy start**, then click its destination. This changes the selected roster and start variant. The game picks the actual start during deployment and uses it as the center for its native patrol logic.

To author a route, open an enemy’s actions and choose **Add waypoint**, then click a tile. The first authored route in the selected roster appears on the map by default. With **Deployment** selected, click an enemy to show its route. Drag a numbered marker to move it, or click its row in the patrol panel and choose a destination. Use the row arrows to change the patrol order. A route can have up to nine points and applies to all three starts for that enemy in that roster. The enemy uses normal walking and waits when the next waypoint is blocked. An empty route uses the original patrol behavior.

The enemy panel includes the Deadly Games order names. **On Guard** limits its green-alert patrol search to two tiles around its start. **Point Patrol** follows the authored waypoints and falls back to **Far Patrol** when the slot has no route. With Deadly Games installed, the editor loads the original waypoint reorder arrows, facing controls, numbered waypoint background and matching tool icons from its archives. Set `JA_DG_INSTALL` if it is installed somewhere other than the default GOG path.

To author hazards, add or open a sector item and choose its **Trap role**. An ordinary item can be booby-trapped. Plastic Explosive can be a linked charge, and a Detonator can be a linked switch. Set the same link on a switch and all its charges. The editor draws the original DG charge and switch artwork when available and checks that each link has both ends before saving. In play, use tactical pickup to interact with a trapped item or switch. Active traps are locked in the sector stash.

Use **Place linked step trigger** for a link that fires when a merc steps on it. Use **Place radio trigger** and **Place radio-linked charge** for JA1's native sector-wide circuit. Both native presets start hidden, as in Sector 48.

To add an enemy, choose **Deployment** at the bottom of the left toolbar, right-click a clear tile, and choose **Add enemy**. This sets all three start variants in both rosters for the next slot and sets the starting garrison size for a new campaign. The editor shows fainter sprites for reserve slots. With no override, it previews six active slots, or four in sectors 49, 50 and 59. Stock campaigns choose a garrison using their difficulty and sector rules. The game supports up to eight native enemy slots per sector. Sector 60 has no stock enemy roster.

Right-click the white-shirt sprite and choose **Move player entry**, then click the new anchor. The game deploys the team around it. Crossing in from an adjacent sector still uses the native edge entry calculation.

Right-click an enemy to find **Starting equipment**. Set **Main Hand** and **Secondary Hand** separately. **Game default** keeps the game's equipment routine and **Empty hand** clears that hand on deployment. The selected items apply to that numbered garrison enemy in either roster when the encounter is initialized.

**Enemy roster** shares the right sidebar with the tool settings. It starts collapsed for tile painting and expanded for other tools. The editor remembers those two preferences separately. The roster lists all eight slots, including reserves. The two item icons preview each slot's main and secondary hand. Select a row to open the same inventory and profile controls available from the map.

Facing, orders, combat attitude, health, skills, experience, and armour are always visible beside the inventory. Set initial facing with one of the eight arrows. The centre sprite previews the angle and restores the roster default when clicked. Left blank, a stat uses its game default. JA1 calculates protection from the helmet, body armour, and vest.

Drag the title bar of an entity's right-click panel to move it around the editor window.

For an enemy carrying a grenade launcher or mortar, place compatible ammunition in any of the five **Enemy drops** slots. The AI checks them in order and spends one projectile per shot. A grenade stack supplies up to five shots, a stack of mortar shells up to two; the weapon is loaded with one round at a time. At death, any compatible rounds left in the slots can drop. A protected campaign item can occupy the third slot.

Equipment, drops and map item pickers show inventory icons beside the item names. The **Added items** group contains installed custom items, including imports from Deadly Games.

Type in **Search items…** to filter the current picker. The mouse wheel scrolls an open picker, and the arrow keys and Enter select a result. The **Qty** column in **Enemy drops** counts physical items. New stacks start at one. A single launcher, mortar, or other non-stackable item shows one while its native record retains its own game-specific values.

The **Roster default** option shows the original item, or **Empty** if its slot begins empty. **No drop** suppresses the slot. Other authored loot is applied at death. To drop a weapon the enemy carries in its hands, list that weapon in a drop slot as well.

Mission item slots are editable in sectors 4, 18, 27, 31, 36, 43 and 54. Crate type is editable where the mission crate tables exist. Crate coordinates remain linked to their native lock records.

## Publishing and compatibility

**Save to game** writes one override under `game/data/maps/sector-NN.jam`. **Restore original** removes it. Publish and then start a new campaign to apply garrison changes and see the full change. Visited sectors and saved strategic or quest state may retain their earlier values. A raw exported terrain map carries its original five tile bytes and tileset. The published sector override also carries locks, placements, starting points, garrison size, equipment, enemy profiles, and drops.

Deadly Games stores authored point patrols in a separate actor format. Stock JA1 uses a random patrol radius around each enemy's starting home. Deadly Games scenario scripting and numbered waypoint authoring are outside the current JA1 tools. Isolated building generation and per-tile water depth were checked against original code. Complete parity for attached rooms, all complex wall joins, and the original map-wide flood cleanup has not been established.

Source findings and exact engine offsets are in `docs/deadly-games-map-editor.md` and `docs/ja1-map-format.md`.

## Verification

The Sector 33 screenshot was reproduced from stock terrain. Correcting the shadow table eliminated the beige placeholder tile and improved the Sector 60 VGA comparison to 37,329 of 37,632 indices. The 81 isolated building tests compared wall, cap and shadow bytes with the extracted Deadly Games routines. The opening tests validated every stock JA1 door and window pair. The water tests covered native directional bank rules and all three depths.

The desktop integration test generated a building with a roof, placed a locked door and window, painted medium water, showed stock ground and crate items, published deployment changes and saved both a configured drop and a suppressed drop. Muted native Sector 60 runs moved a real mercenary from (23,17) to (24,36) on the same terrain after changing the anchor. Native slice and drop tests verified field boundaries, item replacement, suppression, and preservation of the scripted item through the spill hook. The tests are in `temp/map-generator-ui-trial/`, `temp/native-anchor-trial/` and `temp/native-generator-read-trial/`.

The editor test checked both sprite colors and transparency, the context actions, movement, and addition with undo and redo. A muted new-campaign comparison with isolated saves confirmed that the Sector 33 override changed the initial garrison from four to seven and enabled the corresponding seven native actor flags. Logs and the editor capture are in `temp/deployment-trial/`.

The crate and drop editor test verified five visible independent drop rows, replacement in a regular Sector 33 crate, a fresh item in an empty crate, a conditional Sector 4 mission item and a Sector 60 starting supply. A native fixture verified that adjacent XRA bytes were preserved and that the complete edited supply table reached the guest. The staged executable loaded the Sector 33 and Sector 60 overrides during a muted smoke run. Its SHA-256 is `274A756D497F6EA9400B303E32E49D08E9D29904A6E7D1E375CE6ADE93F1BD11`. Results are under `temp/crate-content-trial/`.

The map preferences test closed and relaunched the editor with the same profile and verified the saved viewport, tool and deployment settings. A pixel check verified the original crate artwork with roofs enabled and structures hidden in both a regular sector and a mission sector. Results are under `temp/map-preferences-trial/`.

The equipment test saved both hands, changed a drop independently, switched rosters, and reset the hands without affecting loot. The native fixture exercised the assembled deployment hook and item initializer. A muted Windows run loaded the equipment override. The renderer checks verified the M and D marks, unmarked shallow water, and the 16 × 14 crate item sprite. Results are under `temp/equipment-preview-trial/`. The staged `game/japlus.exe` is SHA-256 `8E70B7D44CBC5FADE0CB67B2BBF6EB17C5A42F3A1307E28C4CD34CA589DBFE6B`.

The editor interaction check verified stock and imported item icons, keyboard navigation, loose item placement without terrain edits, material thumbnails, and active tool feedback. Results are under `temp/map-editor-interaction-trial/`.

The desktop test saved an enemy profile, ammunition in the fourth and fifth drop slots, and item visibility and detection settings. An x86 fixture exercised the assembled garrison and attack-dispatch hooks, including projectile consumption, empty reserves, the remaining-ammunition drop, and protection of a scripted item. A muted Windows smoke run loaded the edited Sector 33 override and closed normally. Live combat targeting and mine encounters remain to be playtested. Results are under `temp/enemy-profile-trial/`.
