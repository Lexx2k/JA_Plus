# Deadly Games features: crouch and shoot, mine spotting, save anywhere

## Blood stains in JA Plus

Set `"bloodStains": true` in `game/settings.json` (or Options, Combat tab) to enable ground stains from visible wounds and deaths. Stains shrink one size at a time over tactical rounds and then disappear. A tactical save records each stain (size, shape, rounds left); leaving a sector clears its stains.

The feature comes from Deadly Games. The first game has no stains: no option text, no stain code and no blood art on its disc. JA Plus draws Deadly Games' own stain pictures and keeps the stains in an array of its own (`source/host/host-zoom.c`), not in the map.

**The art**: `game/data/blood-stains.bin`, made by `node editor/tools/build-blood-data.js [<Deadly Games folder>]` (default `D:/Games/Jagged Alliance - DG`). Deadly Games keeps the stains in its tile sets `DAT/SET00.DAT`-`SET17.DAT`, entries 1292-1331 (the table it reads at `loc_13D5B4`, file offset 0x1434 of the set loaded at `loc_13C180`). Sets 0-9 are the first game's `TILES0`-`TILES9.DAT` plus 82 entries (most other entries byte-identical, same palette indexes), so set n is drawn on the first game's tile set n (byte +3 of `loc_22A035`, mod 10). The pictures are drawing programs in the tile program format (see `host-llasm.c`); the host runs them itself. Pictures: 0-15 four sizes with four shapes each (0 empty), 16 a large stain, 17-19 crosshair markers, 20 a red ring (the dark-rim slot of the empty picture 0), 21-36 the same as 1-16 with a darker rim, 37-39 empty. Deadly Games never draws 16-19: nothing writes those values into the stain byte (its writers are placing, fading, clearing, and the map editor's patrol point numbers 1-10, which it draws with its own picture). It does draw 20: a dark-rim stain of shape 0 (24) fades to 20 before it goes. JA Plus draws 16 for deaths and skips 0 and 20 (the smallest size uses shapes 1-3). The stains differ per set (rim colours match the ground). Without the file the host draws its older plain stain.

**JA Plus rules**: a hit leaves strength 1-3 (damage below 10, below 24, more), a death strength 5; each hit picks a new random shape (the host's own generator, not the game's). Strength 1-4 draws pictures 0-15 (size x 4 + shape), strength 5 the large picture 16, which Deadly Games has but never places, so every blood picture is used. On terrain of class 3 (`loc_284E58`, the same 157-byte table Deadly Games reads as `loc_386F27`) the picture 20 later is used. No stain on terrain 0x6C and up without a second layer, as in Deadly Games. Every 2-4 rounds a stain drops one strength. Save block: mark `BLD` + version 2, sector, one byte per tile = strength << 5 | shape << 3 | rounds; version 1 saves (strength << 4 | rounds) still load.

**Drawing order**: in the tile pass (`loc_169E8`) each tile draws its ground, its layers, the stain and then its item, so an item always covers the stain of its own tile. Items on furniture are drawn in the later object pass (`loc_16F5A`, 3 pixels up and left) and stay above every stain. Stains are clipped to their tile's 16 x 14 cell, so a tile drawn later cannot paint over an item of a tile drawn before; the stain pictures (x 0-15, rows 0-13) and the item icons (x 2-13, rows 5-8) fit their cell anyway.

## Deadly Games items on the ground

An item lying on the map is drawn with the small icon `DAT/SINV.DAT[item picture]` in both games (the first game: 118 icons, table `loc_A6C48`; Deadly Games: 132). Deadly Games renumbered its pictures, so our added pictures 118-149 are not its picture numbers. `node editor/tools/build-item-icons.js [<Deadly Games folder>] [<data folder>]` matches each added item of `items.json` by name with Deadly Games' `EDT/INV.EDT`, takes that item's picture (byte 2 of its 16-byte record in DG.EXE at 0x16c1be) and writes the icon program to `game/data/item-icons.bin` (all 32 Deadly Games items: our picture 118 = Deadly Games icon 24, and so on). The host keeps the programs in an executable buffer (`host-mods-pictures.c`) and `patch-pictures.ps1` (`PICICON`) draws them; a picture without an entry still borrows the icon of the original item it behaves like.

**Deadly Games** (read 2026-11-30 in `temp/dg-listing`; C/L/U as below)

- Setting (C): "Blood Stains OFF" and "Blood Stains ON" are entries 61 and 62 of the 18-byte string list at `loc_10CAC1` (seg02 line 53554). It is option row 11 of the game-setup screen (`loc_ABEC8`), next to turn time, AP limits and funds. Rows are 20 bytes at `loc_109BFE`: word 7 is the first string, word 8 the number of values. The setup screen reads the value of row r from the byte at `0x32C00D + r`, so Blood Stains is the byte at `loc_32C018` and the AP row is `loc_32C017`.
- Drawing (C): in the tile drawing routine `loc_1B900` (line 17440), if `loc_32C018` is set, the tile's stain byte `[edi+0x9]` (12-byte map tiles at `loc_2FBB58`) is below 0x28 and the draw mode is not 0x73, it draws picture `[edi+0x9]` of the table `loc_13D5B4`. JA Plus skips the same mode 0x73.
- Placing (C): `loc_44224(soldier, tile, level)` (line 78342) does nothing when the option is off, the level is above 3, or the ground is 0x6C or more without a second layer. Each tile has a 4-byte record in `loc_2F8A20` (byte 0 rounds left, byte 3 picture). If the record's picture is below 0x28 and the level below 3, the level goes up by one (the records start at 0, so in practice always). Picture = `random(4) + level*4`, plus 20 when it is at most 15 and the terrain class `loc_386F27[ground]` is 3; rounds = `random(5) + 1`. The map byte +9 gets the picture when the soldier is visible.
- Callers (C for the code, L for the meaning): the damage routine `loc_4945C` (line 88984) with level = damage / 15 + the soldier's byte 0x1C0 (critical, L), none when that is 0 or less; `loc_4BBF0` (92134) level 3 (death, L); `loc_153A0` (7965) once a round per soldier with pending damage; `loc_A85A4` (247486) level 3 - random(3); `loc_A1205` (multiplayer, L). `loc_138E4` also works out a bleeding level, (bleeding - 12) / 15 + critical.
- Fading (C): `loc_14F18`, once a round from `loc_153A0`: for each record with a picture below 0x28 the rounds count down; at 0 the picture drops by 4 (one size) with new rounds `random(5) + 1`, or is removed (0x28) when picture % 20 is below 4. The map byte follows when it showed the same picture.
- Saving (L): the stains live in the map arrays, so they are presumably saved with the tactical state.

Survey of both games' recompiled listings, done 2026-11-28 by reading only. Nothing was run. C = confirmed by reading the code, L = likely, U = unverified. Line numbers are in the `seg01.inc` of each game as of that date (JA1: `temp/sr-probe/windows-host`, DG: `temp/dg-listing`).

Note on offsets: reads of the form `mov r,[s+X]; sar r,0x18` fetch the byte at X+3, so some soldier offsets in older notes are 3 too low.

## 1. Crouch and shoot

**Deadly Games**

- Toggle (C): `loc_267D0`, lines 33616-33661 and 34356-34401 (right-click own merc, left-click confirm). If the stance class is 4 it requests state 7 (stand); otherwise `loc_1A74C(soldier,2)` checks 2 action points and `loc_1DEC4(soldier,6,1,0)` requests state 6 (kneel).
- State (C): no flag. The animation state word is `[s+[s+0x1a4]*2+0xfc]`, and a byte table `loc_1060CC[state]` gives the stance height class: 6 standing, 4 crouched. Class 4 covers states 5, 6, 15, 20, 38-45, 47-49.
- To-hit `loc_5E960` (C): +10 if the shooter is class 4 (line 122679), -20 if the target is class 4 (line 122854).
- Height (C for the code, L for the meaning): `loc_48FD0` scales a hit height by class x 1000; muzzle height 3500 instead of 5000 in `loc_6109C`; -1500 in `loc_61D8C`.
- Crouched firing (C): `loc_657A8` (133187-133212) picks start state 0x28 (pistol) or 0x2C (rifle) when crouched, against 0x1C and 0x20 standing. "Return to idle" is `4 + crouched`.
- DG's state table (`0x106286`, 8 bytes per state) equals JA1's (`loc_93164`) for states 0-37, then inserts 20 new states (38-57); JA1 state 38 is DG state 58.

**Jagged Alliance 1**

- The toggle already exists (C): lines 21022-21040 and 21561-21580 (`cmp eax, 0x5 / mov edx, 0x7 ... mov edx, 0x2 / call loc_15960 ... mov edx, 0x6 / call loc_17F90`). Crouched is state 5.
- The target penalty already exists (C): to-hit `loc_56630`, after `loc_567D2`: states 5-7 or 14-16 give `sub esi, 0x14`.
- Missing: the shooter's +10, the crouched aim and fire states, the class table, height scaling.
- The 3-letter animation name table is identical in both games (DG adds only "s_l").

**Port**

- Accuracy only: one site. In `loc_56630` after `loc_56675:` add 10 when the shooter's state is 5. Only useful if a crouched merc can fire without standing up, which was not verified.
- Real crouch-and-shoot: new subsystem. 8 or more new states, the state-definition and frame tables, a fire-state selector (JA1 analogue not located), idle-return sites, and sprites.
- Assets: `SH.DAT` has 1456 frames in JA1 and 1825 in DG; the extra 369 are presumably the crouched firing frames (L). The state-to-frame mapping was not decoded.
- Risks: every JA1 comparison with states 38 and above shifts if states are inserted; appending new states at 68 and up is safer. Whether JA1 bullets carry height as DG's do is unknown.

## 2. Mine spotting

**Deadly Games** (C)

- In the step routine `loc_20D8C` (line 25321), a controlled soldier calls `loc_20A84(soldier, nextTile, &out)`.
- Level = experience level + explosives/20 - (100 - wisdom)/20, minus random(3) under two conditions whose meaning is unknown, minimum 1.
- It scans the next tile and its 8 neighbours for a hidden world item that is a land mine (or bomb types), not already known to the team, on a tile without a blue flag. Detected if level >= the item's trap level.
- The merc halts, speaks or plays "HMM", "Suspicious..." shows, and after 1.5 s the game asks "Place a blue flag here to warn everybody?". No detector is involved.

**Jagged Alliance 1**

- A simpler version already exists (C): `loc_1A6F0`..`loc_1A798` (line ~15913, `cmp al, 0x13 ... cmp al, 0x2c ... mov ebx, [esi+0x18f]`). For team soldiers, if the next tile's world item is 19 or 44 and experience level (+0x192) >= |item byte +2|, it calls `loc_19F30` (speech) and `loc_19D74(soldier, tile)`, which flags the tile (tile byte +1 = 0x86) and halts.
- Metal detector (C): sight scan near `loc_14A37` (line ~7000). With the detector flag `[s+0x177]`, distance <= 1 and a hidden metal item, random(100) < detector condition places the flag.
- Not determined: which code creates world item 19, whether player (17) and enemy (18) mines reach the step check, and the detonation routine.

**Port**: small, 1–2 sites, no new assets. Widen the item test at `loc_1A6F0` to 17/18 with the hidden flag, replace the level compare with DG's formula (JA1 offsets: level +0x192, explosives +0x18F, wisdom +0x18D), and consider scanning the neighbours. JA1 stores the Flagged Mine's detection threshold in its signed condition byte. DG uses a separate trap level. Enemy soldiers must stay excluded.

## 3. Save anywhere

**Deadly Games** (C): one routine `loc_C827C(slot)` writes `GAME%d.SAV`, always with tactical state; quick save is slot 6666. The save screen is reached from the tactical options screen; the only guard is multiplayer.

**Jagged Alliance 1** (C)

- Slot saves `loc_4EBC8(name)` hold no map and are offered only between days (`loc_4FB94`).
- Quick save `loc_2D880` writes `quick.sav` with about 150 blocks: 48 soldiers, world items, the tile map, the combat flag, the current soldier. Restore is `loc_2C898(1)`.
- Keys in `loc_1355B`: Alt-S goes to `loc_138C6`, Alt-R to `loc_138A5`, F10 to the menu `loc_4B788`.
- Guards: Alt-S is blocked in combat at `loc_138C6` (`cmp byte [loc_92DCB], 0x0 / cmp byte [loc_92DC3], 0x0`) unless `loc_92DC3` is set. The menu path (line 90929) also accepts `loc_22A1F9`, the per-game "Set Quick-Save Mode" choice ("No Quick-Save in Combat" / "Quick-Save Anytime!", dialog `loc_4F898`). The command-line word `ALLOWSAVE` forces that mode on at load (`loc_4E93C`).
- A slot save deletes `quick.sav`.

**JAPlus implementation.** Alt-S, F11 and Settings → Save use the same campaign choice and display “Can't save in hostile sectors!” when a restricted campaign still has enemies in the current sector. Stock JA silently skips a blocked Alt-S at `loc_138C6` and omits the unavailable Quick Save action from Settings at `loc_4B9BD`. Tactical Alt-X enters `loc_38084(1)`. Confirming “Exit to DOS?” calls `loc_2D880` and offers “Save day in progress?” regardless of the combat setting. JAPlus retains this exception.

Tactical Settings → Quit now uses those same two JA dialogs. The existing Windows text for the first is “Exit game?”. Settings returns to the main menu after the second answer. Alt-X exits the application. REA's Ghidra analysis of original JA 1.13 code bytes confirmed the branch past the blocked Alt-S call (`ev_7b138e8d43aa37944cacdc150ea1c2a82404cdf97d8c48a24a6c62e9b20926dd`) and the tactical exit path's direct call to the save routine (`ev_303bc593d602c0d9f8728101592f77ad1c0a48ba02d9f71bb40f8be8497d89bd`).

## Crouched firing: the assets (addendum)

Confirmed by the user in play: in the first game a crouched merc stands up to shoot. The pieces Deadly Games adds:

- **Frames** (C): `DAT\SH.DAT` has the same format in both games: a frame count, that many offsets (relative to the end of the table), then raw 8-bit frames without headers (background byte 0x18). Eight direction blocks, each 67 frames of 20x20 followed by 28x32 frames. JA1 (disc copy `temp\sr-probe\windows-host\disc\DAT\SH.DAT`) has 1456 frames, 182 per direction; DG has 1825, 228 per direction (the last direction has one extra at index 162). DG frames 0-181 of a direction are byte-identical to JA1's (checked for directions 0, 3, 7); 182-227 are new. Frame number = direction x frames-per-direction + index, so using DG's file means changing JA1's stride of 182, which was not located.
- **Scripts** (C): each animation state has 80 bytes (40 words) in a table loaded at start: JA1 `loc_106C18`, 0x1540 bytes (68 states) from `DAT\JAGGED.DAT` at file offset 7984; DG `loc_304E60`, 0x1B80 bytes (88 states) from `DAT\BIN.DAT` at offset 480. Words below 350 are frame indexes, 999 ends, 500+n appears to mean "go to state n" (L).
- JA1 kneeling: state 6 = frames 181 180 179 then state 5; state 5 = frame 179 (crouched idle); state 7 = 179 180 181.
- **Deadly Games crouch states** (scripts C, pistol/rifle labels L): 38 pistol raise (frames 189, 190), 39 aim hold (192), 40 fire (192, 194, 195), 41 lower (190, 189); 42 rifle raise (182, 183), 43 aim hold (185), 44 fire (185, 187, 188), 45 lower (183, 182). States 46-57 use frames 196-227 for other new actions.
- **To copy**: frames 182-195 of each direction (112 frames of 896 bytes) or the whole file; the 8 script rows of DG states 38-45, appended in JA1 as states 68-75 with their "go to" words rewritten; the matching 8-byte rows of the state-definition table (`loc_93164` in JA1, `0x106286` in DG); a larger `loc_106C18` and read size. Code: fire-state selection, return to state 5 instead of standing, and counting the new states as crouched in the to-hit test.
