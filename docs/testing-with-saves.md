# Testing with a combat save

A quick save holds the whole tactical situation (soldiers, map, items, whose turn it is), so a test can start inside a fight instead of replaying the menus.

## The backed-up save

`source/tests/saves/combat-1/` is the tracked copy of a quick save made by the user on 2026-11-28 in a sector with enemies, with a squad of eight original mercs (Jimmy, Ivan, Fidel, Hurl, Hector, Ice, Elroy, Wolf). The set is `quick.sav`, `DAY.SAV`, `OFFICE.SAV`, `game0.sav`, `replay.rec`, `sec58.tmp`, `sec59.tmp`; keep the files together.

An installed game keeps its library beside the executable. The picker displays each campaign by its creation date, time and numeric ID. Its directory uses that ID (for example, `saves/game12/` for `#12`). The active tactical files live in `saves/working/`. For a test with an explicit `JA_WRITE_ROOT`, the library defaults to `JA_WRITE_ROOT/saves/` and the active files live directly in `JA_WRITE_ROOT`. Set `JA_SAVE_LIBRARY` to choose a separate library directory.

Within a campaign, `slot1/` holds Quick. **New Save** creates a manual slot. Selecting a filled manual slot asks for confirmation before replacing it. Back up the entire slot directory to keep its tactical files together.

The first import copies earlier numbered slots and loose native saves into the `legacy/` directory of the library, shown as **Legacy Games**. Use a fresh write folder to test this import. Replacing the loose files in a folder that already has an imported library does not repopulate the picker.

## Loading it in a test run

1. Copy the contents of `source/tests/saves/combat-1/` into a fresh `JA_WRITE_ROOT`.
2. Start the build, skip the intros (Escape three times), click **Continue Game** on the main menu. With scripted input: Escape at 1.9, 4.2 and 6.7 s, then a click at window position (190, 148) at 10 s.
3. **Continue Game** resumes the most recently saved slot across all games. With the unmodified combat fixture the first import selects its tactical quicksave.

On the tactical map, Alt-S writes the current game's Quick slot. Alt-R or Alt-L loads it. F11 opens **Save Game** for the current campaign. With **Safe Sectors Only**, enemies in the sector block Alt-S, F11 and Settings → Save. F12 and **Load** open the current campaign's saves. Choose **Games** to go up to the campaign list. Double-click a campaign, or select it and choose **Open**, to browse its saves. Choose a save and click **Load** to restore it. A new game with no saved campaign opens the campaign list directly. In either list the lower-right **Delete** button or the Delete key asks for confirmation over the selected entry. Enter declines. The office and tactical Settings use the same picker.

### Save menu regressions

The Windows scripts under `source/tests/regress/` use disposable saves. Pass the original installation with `-GameFolder` and the JAPlus executable with `-Exe`.

- `test-save-deletion.ps1` exercises the office and tactical Load menus, cancellation, individual and whole-campaign deletion, Continue after restart, and saving again after the running campaign's saves were deleted.
- `test-hostile-exit-save.ps1` loads a restricted campaign in a hostile sector and checks both answers to **Save day in progress?** through Alt-X and Settings → Quit. It also checks cancelling Quit and resuming a saved tactical position from the main menu.

## Test switches for situations a save rarely reaches

Environment variables, read by the host; leave them unset in play.

| Switch | What it does | Log lines |
|---|---|---|
| `JA_DUTY_TEST=1` | 300 tactical frames after the map is up, runs the game's day-end duty work once (`loc_4B48C`: patients, doctors, training, repair) and logs every item condition of the squad before and after | `Duty test before/after`, `Repair:` |
| `JA_AB_TEST=1` | 300 tactical frames in, the enemies left in the sector die through the game's own death routine (`loc_3A4A4`), so the combat ends as in play and auto-bandage is offered | `Auto-bandage:` |
| `JA_AB_LOG=1` | logs auto-bandage's decisions (medics, routes, jobs) | `Auto-bandage:` |
| `JA_MICKY_FORCE=1`, `JA_MICKY_SEED=<n>`, `JA_MICKY_RIVAL=<n>`, `JA_MICKY_BID=<n>` | Micky comes, with fixed random numbers; the second customer bids in the first n decisions; the first n bid boxes are answered with the amount they show | `Micky:` |
| `JA_TRAVEL_LOG=1` | logs every edge-travel test at the screen edge | `travel` |

Checked 2026-12-01 with `JA_DUTY_TEST` on a day-5 save (Elroy on REPAIR with a Tool Kit at 97 %): his 104 points all went to the off-duty Jimmy (patient), whose items went from 85, 69, 80, 98, 72 and 97 % to 100 % and the last from 78 to 83 %; on-duty mercs were untouched and the Tool Kit wore to 96 %.

## Scripted path without a save

New game: Escape x3, **Start New Game**, pick a difficulty, then the office. The table opens A.I.M. (hire with a click on the merc's face; the next and previous arrows are at the bottom). Leaving A.I.M. asks for the helicopter charge. The bed starts the day (helicopter arrival, then the island map with Jack talking, then OK to deploy). The door quits to the main menu. The landing sector has no enemies: walk to the left edge and leave the sector to find them.

The test harness used for the engine patches is in a temp folder of the session that wrote them (`build3.ps1` builds a separate test exe with all patches applied, `run.ps1` runs it with a list of timed input events and frame captures); the host's own probe events (`JA_PROBE_EVENTS`, `JA_CAPTURE_PREFIX`) do the work.

## Launcher and mortar combat check

The muted Sector 59 run under `temp/launcher-combat-trial/natural/` loaded an isolated copy of the combat save and an editor-generated override. The test harness established firing lanes and contact with the mercenaries. The live AI selected and executed the attacks. The harness then triggered the game's normal death routine at the indicated shot counts and inspected the items actually placed on the map.

| Enemy | Starting ammunition | Shots | Ammunition on the ground at death |
| --- | --- | --- | --- |
| 40, mortar | One shell each in Drop 4 and Drop 5 | Two | None. The ordinary loot and protected story item remained. |
| 41, grenade launcher | Three fragmentation grenades in Drop 5 | One | One stack of two grenades. |

The same editor integration run checked reserve inventory, the second roster, side-by-side inventory and profile controls, directional facing, item search, mouse-wheel routing, quantity display, and popup positioning. The test save and diagnostic executable stayed under `temp`. The staged game executable contains the planner and ammunition fixes.

### Mortar reserve and spotter check

Muted campaign probes loaded the actual Sector 3, 6, and 18 map records. The fixtures set up contacts on open terrain and used the native attack and death handlers with a separate save folder. The earlier Sector 18 check supplied two team reports and zero personal contacts. The planner selected indirect fire and launched a shell. The fixture advanced the pending-attack step because its crew was outside the normal turn order. The two-shell check used a second controlled target window and advanced the native firing command. It counted only actual shell projectiles and exercised the normal attachment, reserve consumption and corpse spill code.

| Sector | Shells fired | Shells recovered |
| --- | ---: | ---: |
| 3 | 0 | 2 |
| 6 | 1 | 1 |
| 18 | 2 | 0 |

The installed Windows build opened and closed on mute, loaded all 47 overrides, and reported enhanced AI enabled. The installed binary defaults the radio gate to mortar item 141.

### Deadly Games scatter check

The weapon patch matches the scatter branch at DG `loc_62922`. It triples the base offset for the item in the shooter's hand when it uses the throw action type, then applies the native direction and rounding rules. The mortar and hand-thrown grenades use that action type. The grenade launcher uses the gun action type even when loaded with the same grenade.

Four muted runs loaded separate copies of the Sector 59 combat quick save. The fixture set up a ten-tile firing lane and supplied a known miss roll. The running game dispatched each attack, calculated scatter and simulated the projectile. The scatter values below are native map-coordinate units.

| Attack | Base offset | Applied offset | Observed result |
| --- | ---: | ---: | --- |
| Mortar | 15 | 45 | Shell exploded three tiles from the aimed tile. |
| Hand-thrown frag grenade | 30 | 90 | Grenade exploded seven tiles from the aimed tile. |
| Grenade launcher with a frag grenade | 10 | 10 | Grenade exploded one tile from the aimed tile. |
| M16 rifle | 10 | 10 | The shot used the ordinary bullet path. |

All four runs exited cleanly. The logs and temporary test executable are under `temp/scatter-combat/`. The fixture only runs in the diagnostic executable.

### Merc portrait enemy count

The top-right digit uses the original F9 personal sight count at soldier offset `0x1D5`. The original portrait painter places the action icon lower and to the left. The first-aid routine assigns icon `0xB8` to the merc giving aid and `0xB9` to the patient. Action points are printed at the bottom right.

A muted Sector 59 combat fixture called the native visibility and first-aid routines. Two mercs saw two enemies each, and a third saw zero. Frame captures showed both red digits alongside the treatment icons and action points, including in the sector overview. After the enemies moved out of sight, both digits cleared and the treatment icons remained. The logs and captures live under `temp/portrait-combat/`.

The badge uses the same horizontal anchor and number format as the action points. Left-clicking it cycles through currently visible opponents for that merc and calls the original red-beacon routine. The muted Sector 59 replay held the first click, marked two opponents in succession, clicked another merc's badge, then returned to the first merc and confirmed wraparound. Each press produced one marker, the selected merc stayed the same, and the last enemy marker expired on the native five-second timer. After the count reached zero, clicking the same spot selected the merc as an ordinary portrait click. The scripted input, captures, and log are under `temp/portrait-beacon/aligned/`.
