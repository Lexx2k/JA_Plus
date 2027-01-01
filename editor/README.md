# JA+ Editor

[Download JA+ Editor.exe for Windows x64](https://github.com/Lexx2k/JA_Plus/raw/refs/heads/main/editor/JA%2B%20Editor.exe). The EXE includes Electron and Node.js and works offline.

Browse and edit the mercs and items of Jagged Alliance 1 (English GOG release, version 1.13), with Deadly Games as a second, read-only source.

1. Put the EXE beside `japlus.exe` to use that installation's `data` and `saves` folders. If you have the full repository, leave it in `editor\`. For a separate workspace, put the EXE in an empty writable folder. It will use `game\data` and `game\saves` there.
2. Double-click **JA+ Editor.exe**. It unpacks its runtime under `%LOCALAPPDATA%\JA+ Editor` on first launch.
3. If prompted, select the original GOG installation containing `JA.EXE` and `JA1.gog`. The editor remembers your choice. The first launch takes longer while it reads the disc image.

## Finding and editing records

- In Mercs, Items, Recipes and Micky, press **Ctrl+F** to search by name or ID. Press **Enter** to open the first match. Use **↑** and **↓** to browse the list or **Home** and **End** to jump to either end.
- Expand **Set by the game while playing** once to keep it open across mercs. Each collapsible section remembers its own state in the editor, including after a restart. Closing a section keeps it closed until you open it again.
- Hover over an icon to see its action. The **+** beside the search box creates a merc or item. Recipes and stock have their own **+** beside the entry title.
- The curved arrow beside a record reverts only that entry. The disk and circled **×** at the top save or discard changes across the four data tabs. The clock arrow restores the original base data after confirmation.
- Map, Scripts and Savegames each have their own save controls. In a saved merc’s inventory, select **Show raw bytes** to inspect or edit the 12 bytes for each slot.

## The data folder

All merc, item and recipe data lives in `game\data\` as plain JSON that can also be edited by hand. The editor loads from it and **Save to game** writes it; the game reads it at start. The installed game's own files are never written.

| File | Holds |
|---|---|
| `mercs.json` | every merc: names, fee, level, attributes, skills, equipment (10 item numbers: main hand, other hand, helmet, eyes, ears, chest, vest, three pockets), hiring and contract values, biography |
| `items.json` | every item: name, description, use, range, units, condition flags, and a `weapon` block (class, ammo, damage, speed, raise, move) for weapons, `pockets` (how many pockets it gives when worn; 2-5 Pocket Vests have 2-5 built in) |
| `recipes.json` | the recipe list in order: `use`, `on`, `result`, `how` |
| `portraits\<merc>.png`, `<merc>-face.png` | portrait sheet (148x69, or just a 56x50 face) and small face (28x29) of an added merc, ordinary PNG |
| `pictures\<number>.png` | picture of an added item: ordinary PNG, 16 high and 42, 30 or 16 wide; see-through pixels stay see-through, half see-through ones are the shadow |
| `crouch-fire.bin` | the crouched firing animation taken from Deadly Games (built by `tools\build-crouch-data.js`) |

One entry per line. A merc or item missing from its file keeps the game's original values, and so does a field missing from an entry. Field names and their places in the game's records are defined once, in `app\data-format.js`; `tools\gen-host-fields.mjs` turns that into the header the game host compiles (`host-mods-fields.h`), so the editor and the game cannot drift apart. Run it after changing `app\data-format.js`.

**Save to game** writes to the data folder directly, and F5 reads the files again. The window remembers its size and position.

## Building from source

In a checkout the launcher uses the live files in `app\`, `desktop\` and `tools\`. To refresh the standalone download after editing those files, run this from the repository root in PowerShell. The build downloads and verifies the pinned Electron runtime. You can also supply the official ZIP with `-ElectronZip`. Omit `-GameInstall` for public builds because it embeds a local fallback path.

```powershell
& '.\editor\tools\Build Windows Editor.ps1'
```

To use the browser editor, open `app\index.html` after launching the desktop editor or running `node editor/tools/extract.mjs` from the repository root. Chrome and Edge ask for the data folder on the first save. Firefox downloads `ja-editor-save.json`, which **tools\Apply saved changes.cmd** can apply.

**Restore originals** removes the data files. **Discard changes** drops unsaved edits. After editing the files by hand, press F5 in the desktop editor.

The game side: the host reads the JSON files at start (`host-mods-data.c`), fills the item, weapon and recipe tables in memory, and writes the merc profiles, biographies, item texts and the portrait archive as generated files into its write folder, where the game's own loaders pick them up. Until that loader is in the staged build, the game ignores the data folder except for `crouch-fire.bin`.

A campaign already in progress keeps the merc data stored in its save file; new values show up in a new game.

## Added mercs

The game came with 60 A.I.M. mercs. Our game build (with `patch-roster.ps1`, see `docs\engine-expansion-survey.md`) accepts 31 more, numbered 67 to 97. Slots 60–66 are natives, Jack, Brenda and Santino. Slot 98 is reserved for the campaign's custom mercenary. In the editor:

- **+ New merc** creates one from a template; **Remove merc** clears it.
- **Custom 1** under **Added** sets the starting equipment for newly created custom mercs. Identity, attributes, skills and appearance are chosen in-game.
- On a Deadly Games merc page, **Add to the game** (or **Add all new mercs**) creates it as a new merc with its Deadly Games portrait, stats, biography and first equipment kit.
- **Choose picture** takes any image file, crops it to the face shape and converts it to the game's portrait colours. Eye and mouth frames repeat the face, so an imported face does not blink or move its mouth.
- **Voice.** A merc with recordings of his own in `game\data\voices\<merc>` (the Deadly Games mercs: A.I.M., field and end-of-day lines, battle sounds, names, and a talking face in `game\data\portraits\<merc>-talk.png`) speaks with them; the Voice section lists what he has. **Missing lines from** (profile byte 78, unused by the original game) names the original merc who speaks any line he has no recording of. A merc without recordings shows **Speaks as** instead: he borrows that merc's voice, spoken lines and face animation for everything.

### Living portraits

On a merc page the portrait behaves as in the game: it blinks, a click plays one of the merc's A.I.M. lines (his recording, with its text under the portrait) while the mouth moves, the next click turns the face into the skull the way the game shows a merc dying, and the next one brings him back. `app\merc-faces.js` follows the game's own code (talking head loop `loc_28034`: eye states `loc_27E38`, 100-399 ms per frame and 1-3 s between blinks; mouth `loc_27FB8`, a random allowed frame every 50-149 ms while the sound plays, not driven by its loudness; eye frames 46x23 at x 56 over face (5,5), mouth frames 46x20 at x 102 over face (5,30); dying strip as in `loc_65FB0`, ten frames 30 ms apart, the skull stays). The sound and the dying frames come from `app\data\faces\<merc>.js`, written by `tools\extract-faces.mjs` when the editor starts (only rewritten when their sources change; about 110 MB for all mercs): original mercs from the disc's `AIM\<merc>` archive, `EDT\AIMQUOTE.EDT` and `DAT\MF1.DAT`/`MF2.DAT` (drawn in the colours of `FACES.PCX`, as on the tactical screen); added mercs from `game\data\voices\<merc>\aim\` (real recordings only, not the synthetic `*_gen.wav`), `stringtable.xml` and `portraits\<merc>-talk.png`, or those of the merc they speak as. The natives have no recorded lines.

Saving added mercs writes, besides the files above: `EDT\NEWPROF.EDT` and `EDT\BIOQUOTE.EDT` with 99 records, `DAT\MAIN.DAT` (the installed archive plus portrait entries named `67`, `68`, ...; 256 entry places instead of 160) and `ja-faces.bin` (small faces: 8-bit, 320 wide, 87 high, a 28x29 cell per merc in rows of 11 starting with merc 67, colours of `FACES.PCX`). A game build without the roster patch ignores the extra records and entries.

Checked in a test build on 2026-11-28: an added merc appears on the A.I.M. screen after merc 59 with its own name, stats, portrait and biography, answers with the borrowed voice lines and can be hired. Not checked: a full mission with an added merc. Known gap: the save game stores profiles 0-59 only, so what the game changes in an added merc's profile during a campaign (availability, grudges) is not kept across save and load.

## Added items

The game came with 136 items. Item numbers are one byte, so 136 to 255 are free for added items. In the editor they are ordinary entries of the Items list, under the category of their kind: **+ New item**, **Remove item**, the same fields as original items, a Weapon section for any of them (class "Not a weapon" turns it off), and **Behaves like**: the original item whose fixed behaviour (sounds, armour values, slot) the game uses for it. Items taken from Deadly Games have no **Behaves like**: they carry their number in Deadly Games (`"deadlyGames"` in `items.json`, section **Deadly Games item**) and behave as they did there; the game sorts them by their own weapon class, use and armour, and their sounds, loudness, armour, enemy threat and blade wear come from `weapons.json` (see `docs/deadly-games-item-behaviour.md`).

Saving writes their names and descriptions into `EDT\INVQUOTE.EDT` (256 records) and their records into the `added` part of `ja-tables.json`: `items` as `[item, 12 bytes]`, `weapons` as `[item, 6 bytes]`, `like` as `[item, original item, Deadly Games number or 0]`.

The first start also adds the Deadly Games items the first game does not have (136 to 166), with the weapon records and the recipes from Deadly Games' own tables (silencer and scope fits, Steel + gun gives the modified gun). They get their own Deadly Games pictures, translated to this game's item colours, as picture numbers 118 and up; saving writes those to `ja-item-pictures.bin` (a count byte, then per picture: number, width 42/30/16, the original picture whose small map icon stands in, 16 rows of pixels). The game draws them through `patch-pictures.ps1` and `host-mods-pictures.c`; checked in a test build by giving an original item picture 118 and opening a merc's gear list. The Grenade Launcher, Mortar and Mortar Shell are added working (their behaviour is ported, `patch-weapons.ps1`); the Chain Saw and Hedge Trimmer use the stab action, which is what Deadly Games does with their use type 144.

**The game does not use added items yet.** The engine patch that lets the item, weapon and stock lists grow is in progress; until it is in the game build, added items are editor data only, and a merc or recipe that refers to one will not work in play.

## Folders

| Setting | Default | Used for |
|---|---|---|
| `JA_INSTALL` or `--install` | `gameFolder` in `game/settings.json`, then the build fallback or `D:\Games\Jagged Alliance` | Original JA1 installation, including `JA.EXE` and `JA1.gog` |
| `JA_CD_ROOT` or `--disc` | Assets from `JA1.gog`, or `..\temp\disc` if there is no image | Item pictures, campaign and map data, and original speech |
| `JA_DATA_DIR` or `--data` | `..\game\data` | the editable data files |
| `JA_DG_INSTALL` or `--dg` | `D:\Games\Jagged Alliance - DG` | Deadly Games data |

The editor uses Windows' built-in `tar.exe` to extract the asset folders from `JA1.gog` into `temp/editor-disc/`. The first launch extracts them, and later launches reuse the cache. The original installation is only read. Press F5 in the desktop editor to pick up a change to `gameFolder`.

The desktop map editor loads its Deadly Games lock, patrol, trap and toolbar graphics from `desktop/dg-map-art.json`. To rebuild the bundle from an installed copy, run `node editor/tools/extract-dg-map-art.cjs` from the repository root.

## Where the data comes from

| Data | File | Layout |
|---|---|---|
| Merc profiles | `EDT\NEWPROF.EDT` | 64 records of 90 bytes, plain text |
| Merc biographies | `EDT\BIOQUOTE.EDT` | 60 records of 320 bytes, coded text |
| Merc portraits | `DAT\MAIN.DAT`, entries `0` to `66` | PCX, 148x69; the face is the top-left 56x50 |
| Item names and descriptions | `EDT\INVQUOTE.EDT` | 136 records of 270 bytes: name (30), description (240), coded text |
| Item table | `JA.EXE` at `0xDBE9E` | 136 records of 12 bytes |
| Weapon table | `JA.EXE` at `0xDBCDB` | items 1 to 16, 6 bytes each |
| Recipe (combination) table | `JA.EXE` at `0xDBB4E` | 82 records of 4 bytes: item, item, result, kind |
| Item pictures | disc `DAT\INV.DAT` | count, offsets, then 8-bit pictures 16 pixels tall (42, 30 or 16 wide), palette of `PANELS.PCC`; colour 0 is see-through, colour 23 (cyan) is shown as a shadow, which is an assumption |

Coded text: each character is stored one higher (spaces are stored as they are), the text ends at a zero byte, and the rest of the record is filler.

The `JA.EXE` offsets apply to the executable with SHA-256 `93c51ff7...6559fe6` only. With any other executable the editor leaves out the item table, weapon data and item pictures and says so. In the recompiled listing (`seg01.inc`, `seg02.inc`) an address is the file offset minus `0x470A4`.

### Merc record (90 bytes)

Worked out from the code that loads `NEWPROF.EDT` (`loc_379B4`), copies a profile into a soldier (`loc_21B74`), decides whether a merc joins (`loc_219CC`) and handles complaints and raises (`loc_44634`). Nothing here was tested by changing a value and playing.

| Offset | Meaning |
|---|---|
| 0, 10 | short name (10), full name (30) |
| 40 | daily fee (16-bit) |
| 42, 44, 45, 46 | health, agility, marksmanship, wisdom |
| 43 | start value of a 0-100 pool; the game sets it to 100 when hiring |
| 47 | quirk class: 0 none, 3 psycho (joins despite a hated merc and kills that teammate), 7 natives; 1, 2, 4, 5, 6, 8 have their own code paths that are not decoded |
| 48, 49, 50 | raise % that settles a complaint, raise % that earns another try, number of tries (250 = unlimited) |
| 53 | hire requirement: 1-100 = completed days, above 100 = success points + 100 |
| 54, 55, 57 | fatality, turnover and non-payment rate (%) at which he leaves or refuses (101 = never) |
| 56 | bad days in a row tolerated |
| 58 | merc he comes to hate once both are on the team (99 = none) |
| 60 | merc he will not join a team with (99 = none) |
| 59, 61, 62-63, 75, 76, 77 | set while playing: grudge merc, refuses to return, pay owed, availability, two more grudge mercs |
| 64, 65, 66, 67, 68 | medical, mechanical, dexterity, explosives, experience level |
| 72, 73 | map figure colour, inventory body picture (`BODYn.PCC`) |
| 74 | skill trend: 0 static, 1 improves, 2 deteriorates |
| 80-89 | starting equipment as item numbers: main hand, other hand, helmet, eyes, ears, chest, vest, three pockets |
| 51, 52, 69, 70-71, 78, 79 | no code that reads them was found |

At load the game itself changes three bytes (`loc_503F8`): Stella 58 and 60, Fidel 57, Biff 57. The published stats of Ivan, Mike, Fidel and others match the attribute order. Pockets come from the vest (items 50-53 give 2-5); the editor does not allow pocket items beyond the vest.

### Item record (12 bytes)

| Offset | Meaning | Evidence |
|---|---|---|
| 0 | use type: 146 fire, 149 throw, 150 stab are tested by the code; other names follow from the items | `loc_56310` |
| 1 | menu type (row of the action table at `loc_94C00`); the names in the editor are inferred | line 34462 |
| 2 | picture number in `INV.DAT` | |
| 3 | units when new: magazine size for guns, count for stacks, 99 = single item | reload code |
| 4 | stack size (units that each keep their own condition) | repair loop |
| 5 | wears out and can break in use | `loc_38AC8`, `loc_59A54` |
| 6 | damaged by water: 10% chance per move on water terrain | `loc_407B8` |
| 7 | can be repaired | `loc_48684` |
| 8 | has a condition value (otherwise always 100) | line 89710 |
| 9 | range; the distance is compared with range x 15, 1 = touch | `loc_39FF7` |
| 10 | takes half wear | `loc_38AC8` |
| 11 | not kept when dropped on water; one reference, so the least certain | `loc_3FC78` |

### Weapon record (6 bytes, items 1 to 16)

| Offset | Meaning | Evidence |
|---|---|---|
| 0 | class: 1 pistol, 2 shotgun, 3 rifle, 4 blade (names inferred) | |
| 1 | ammunition item | reload code |
| 2 | action points added to raise the weapon when not already aiming | `loc_56310` |
| 3 | speed: a higher value lowers the action points per attack | `loc_564F8` |
| 4 | tiles moved this turn before aim suffers, 5 points per extra tile | line 109290 |
| 5 | damage, plus or minus 15 at random | line 55697 |

### Recipes (4 bytes each)

Item used, item it is used on, result, kind. A result of 0 means the first item is attached and no new item is made; the scope and silencer checks (line 47785) look for a record naming them with the gun. Kind selects the handler (`loc_4A4DC`): 0 always works, 1 skill check where failure damages both parts, 2 skill check, 3 a check on another skill (explosives, judging by the recipes that use it), 4 merges two of a kind by adding their condition.

The game has 82 records at `loc_94AAA` and both loops over them stop at 82. `patch-recipes.ps1` (run by `build-and-probe.ps1`) points the code at a 128-record array in `host-mods.c` and raises both bounds; 128 is the limit because the record number is passed on as a signed byte. Records 82 to 127 are saved in `ja-tables.json` with offsets that continue past the original list. A host built without the patch ignores them. An all-zero record is a free place.

Guns are items 1 to 14 in the code (`cmp eax,1` / `cmp eax,0xe`), so a gun cannot be placed in another slot by data alone.

## Deadly Games

Read from `EDT\PROF.EDT` (96 records of 144 bytes), `EDT\BIO.EDT`, `EDT\INV.EDT`, `DAT\MAIN.DAT`, `DAT\INV.DAT` and `DG.EXE` 1.13 (item table at `0x16C1BE`, 126 records of 16 bytes: the 12 bytes above, a 16-bit price and two more bytes; weapon table at `0x16BB52`, 8 bytes per item). The first 32 bytes of a Deadly Games profile and most bytes after the skills are not decoded.

The Deadly Games mercs that the first game does not have are added automatically as mercs 67 and up the first time the editor starts (as changes; Save to game keeps them). After that they are ordinary mercs; their entry on the DG mercs tab opens the merc in the Mercs list. Gus, the mission giver, is left out (he has no portrait) and can be added by hand.

Deadly Games items cannot be added to the game yet: its item list is fixed at 136 and guns are tied to items 1-14 in the code (see `docs/engine-expansion-survey.md`). Until then the DG items tab works like the Items tab, with the same fields and filters plus price, shop tier, mission-goal flag and weapon rating. Edits are saved to `ja-deadly-games-items.json` in the overlay folder, which the game does not read, and kept for when the list can grow. "Copy into this slot" overwrites an existing item's name, description and statistics now (its picture stays). How the new items behave in Deadly Games is in `docs/deadly-games-item-behaviour.md`.

## Sources

No public documentation of these formats was found; the layouts were worked out from the files and the recompiled code. The only earlier tools found (JAEDIT 1.5, JAHACK1, both 1995-96) edit save games.

## Micky the arms dealer

The **Micky** tab edits `game\data\micky.json`: whether he visits, the chance per day that he shows up (85 % as in Deadly Games), the first day, how long he takes to appear on the map screen, the chance that a gun comes with its ammunition, and his stock. Each stock row names an item, one of three groups, and how many he offers (one, up to a full stack, or ammunition in fives). An offer line picks a group with equal chance and then a row of that group. Each row has a **chance** against the rest of its group (`"chance"` in `micky.json`, 0-100, default 100): at 100 every row comes up equally often, exactly as in Deadly Games; 50 makes a row half as likely; 0 keeps the row in the list but he never offers it, also not as ammunition thrown in with a gun (filter **Never offered**). The list shows each row's resulting chance per offer line.

Prices are item values: `price` and `shopTier` in `items.json`, edited in the item's **Micky** group or on the stock row. An item without a price is never offered. `tools\import-dg-micky.mjs` rewrites stock and prices from Deadly Games' own tables (56 stock rows, 70 prices). Launcher, mortar and mortar shell are left out of the stock until their behaviour is ported (the import tool adds them back; remove them again or pass `--with-inert`).

The game does not have Micky yet; it ignores `micky.json` and the price values for now. Concept and study: `docs\deadly-games-micky.md`.

## Metavira maps

The desktop editor includes **Metavira**, a 60-sector selection view using the original campaign artwork, and **Map**, a native terrain editor. It supports named ground, wall, building, water and sap-tree brushes. Saved sector overrides live under `game/data/maps/` and are used by the Windows build. See the [map editing guide](../docs/map-editor.md).

## Savegames

The **Savegames** tab opens a save of the game and writes it back, to make debugging easier. The desktop window lists `game/saves` straight away (or `JA_SAVES_DIR`); in Chrome and Edge **Open saves folder…** asks for it once; **Open file…** takes a single save, and Firefox hands the edited save over as a download with the same name. The list groups **Load Game slots** by campaign, including Legacy Games, and shows the day, sector and save time, each with its tactical save and the saves of the start of the day and the office, and below them the write folder's own files.

What can be edited: money, day, clock and squad sector; each merc on the map (health and its maximum, energy, the seven attributes and skills, level, quirk, name, profile, map tile) with all twelve inventory slots (item, units = rounds in a gun or pieces in a stack, condition, the conditions of further stack pieces, an attached round, and the raw 12 bytes); the other soldier records in use (guards, people, enemies); the save's own copy of profiles 0-59 (fee, base stats, availability, grudges); the base stock (add, remove, change pieces); the sector table (flags, enemies, mercs, guards, trees, the eight garrison places); and any byte in a hex view. Quick buttons heal or rest the team, repair its gear, set its skills to 100 and add $10,000.

Only the bytes of edited values change; the base stock is the one part whose length can change, and everything after it is moved along unchanged. The first save of a file keeps the file as it was beside it as `<name>.bak`. Loading a slot in the game copies the slot's files over the write folder's, so edit the slot you are going to load. The write folder and the current campaign and slot (`game/saves/current.txt` in the installed layout) normally hold the same files; saving one of them writes the other too when it held the same state before. The file layout is in `docs\savegame-format.md`; `tools\test-savegame.mjs` checks reading and writing on a folder of saves (it only reads them; `--out <folder>` writes the edited copies).
