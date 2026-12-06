# Enemy AI: Jagged Alliance 1 against Deadly Games

Read-only comparison of both recompiled listings, done 2026-11-28. Nothing was run. C = read on both sides, L = matched by position and calls but not read through, U = unverified. Helper files from the survey (function matching, call graphs) were in a temp folder and are not kept.

## Main finding

The AI is one contiguous module in both games, in the same link order: JA1 `loc_6D1A8`..`loc_72670`, DG `loc_9547C`..`loc_9BC8C`. It is the green / yellow / red / black alert scheme. Deadly Games keeps the skeleton, replaces the cover evaluation and the attack-or-hide decision, and adds crouching, launcher and mortar use, a mortar-spotter and scripted patrol routes. The readmes say nothing specific about AI.

The JA1 routine that rates a man's threat is `loc_6F8DC` (guns 1..14 score 3 x item id, knives +2 or +5, throwables +15); `loc_93738` near line 32845 is UI drawing, not AI.

## Routines

| Role | JA1 | DG | Changed |
|---|---|---|---|
| Per-enemy turn handler | `loc_6D1A8` | `loc_9547C` | Rewritten around network packets; same core. C |
| Dispatch on alert byte | `loc_6D7C0` (table `loc_6D7B0`) | `loc_95C1C` | DG adds scripted-destination action 0x14. C |
| Action point cost per action | `loc_6D864` (table `loc_6D820`, 17 actions) | `loc_95D2C` (21) | DG adds 15 = crouch (2 AP), 17-20 = moves. C |
| Execute action | `loc_6D904` | `loc_95EFC` | DG adds crouch and a path check. C (skimmed) |
| Green (patrol) | `loc_6DB10` | `loc_96544` + `loc_96244` | DG adds waypoint patrol. L |
| Yellow (heard noise) | `loc_6DEE8` | `loc_9692C` | Same structure; 7 orders instead of 5; crouch at the end. C (tails) |
| Red (knows of enemy) | `loc_6E3F4` | `loc_96ED0` | New branches (D7-D9). C |
| Black (enemy in sight) | `loc_6EB54` (thresholds `loc_6EB40`) | `loc_976F4` | Decision core replaced (D1-D6). C |
| Morale 0..4 | `loc_6F314` | `loc_98044` | New formula. C |
| Threat value of a man | `loc_6F8DC` | `loc_983C8` | Different terms. C |
| Cover value per opponent | `loc_6F750` | `loc_997A4` + `loc_99638`, `loc_99570`, `loc_995E4` | New code. C |
| Find best cover | `loc_70850` | `loc_99B7C` | Returns "% better". C |
| Run-away spot | `loc_70FD0` | `loc_9A2E4` | L |
| Best shot | `loc_71590` | `loc_9A940` | Small rule change. C |
| Best throw | `loc_717F8` | `loc_9AC00` | Plus launcher/mortar and grenade discipline. C |
| Best stab | `loc_71DD4` | `loc_9B43C` | L |
| Damage estimators | `loc_7208C`, `loc_72250`, `loc_723D0` | `loc_9B744`, `loc_9B8F0`, `loc_9BB0C` | Not read. L |
| Radio: what I know that the team does not | `loc_705F4` | `loc_99220` | DG adds a count mode. C |

JA1 Black logic (C): no action points, do nothing. In gas without a mask or with breath below 5, flee. Evaluate shot, throw and stab and keep the highest. Attack only if the hit chance reaches a morale-indexed threshold (morale 0..4: 75 / 10 / 25 / 25 / 50). Otherwise morale 0 flees; else take cover; else attack anyway; else turn to face.

JA1 Red logic (C): radio with a chance from knowledge, orders, attitude and morale (before the sector is alerted the chance is the difficulty table `loc_95C5A` = 50/80/95), then a points contest between seeking the opponent, helping toward noise, and hiding.

## Differences

Black:

- **D1** (C, new code): DG drops the fixed thresholds. It attacks only if offense >= defense, where offense is the best hit chance and defense is the "% cover improvement" from `loc_99B7C`. Morale scales one side by 1.25 or 1.5; breath and orders/attitude shift it. Site `loc_97BC9`..`loc_97CC2`.
- **D2** (C, new code): cover value includes the enemy's best hit chance after sidestepping to an adjacent tile, own threat x action points left, a morale-dependent range preference, and a minimum of 5% better.
- **D3** (C, small): gas/water escape and seek-friend come before attack evaluation (`loc_977E9`); hopeless morale flees only if no cover was found.
- **D4** (C, small): a gun below condition 10 is not considered.
- **D5** (C, DG-only): crouch before firing if 2 action points are spare.
- **D6** (C, small): radio can be chosen from Black, chance = count x 25 (`loc_97DB5`).

Red:

- **D7, D8** (C, depend on DG items): indirect fire with launcher and mortar; a mortar-spotter global.
- **D9** (C): low breath leads to crouch; "patrol 30 turns in Green" is replaced by crouch or flee when under fire.

Scoring:

- **D10** (C, small): the best shot may switch to a target with a lower hit chance if its attack value is higher, unless the chance is under half the current best while that target is still healthy (`loc_9AB4E`..`loc_9AB90`). JA1 requires a strictly higher chance (`cmp cl,ch / jbe`).
- **D11** (C, small): a throw is not made when fewer than 2 targets are seen unless own life is at most half (`loc_9AE8B`).
- **D12** (C, new formula): morale is a pairwise threat-weighted ratio; attitude 1 never goes hopeless, attitude 2 is forced to 1; knowledge weights 25/100/90/75/60 (`loc_11978C`) against JA1's 60/70/80/50/100/90/80/70 (`loc_6D1A0`).
- **D13** (C): threat value adds level instead of multiplying, adds health/10, weapon term from a table.

Constants:

- **D14**: cover search radius by difficulty: JA1 3/5/7 (`loc_95C60`), DG 1/3/5/7/9 (`loc_105F5C`), then adjusted by attitude and capped at breath/10 and at AP/2 when alert >= 2.
- **D15**: radio table 50/65/80/90/95 against JA1's three levels.
- **D16**: orders have 7 values in DG (JA1 0,1,2,3,4 map to DG 0,2,3,5,6).

## Soldier fields (JA1 offset, DG offset)

Tile, x, y: 0x114, 0x116, 0x118 / 0x14C, 0x14E, 0x150. Opponent list: 0x13A / 0x9C. Active, in sector, life: 0x182, 0x138, 0x183 / 0x1A9, 0x1AA, 0x1AB. Breath: 0x18A / 0x1C4. Action points: 0x1A5 / 0x1D8. Facing: 0x1A1 / 0x1D4. Slot id: 0x17A / 0x176. Alert: 0xBB / 0x1B7. Action and its data: 0x1D1, 0x132 / 0x19B, 0x166. Attitude, orders: 0x1D3, 0x1D4 / 0x19C, 0x19D. Under fire: 0x1C4 / 0x1E5.

JA1 picks opponents by slot range (enemies are slots 0x28 and up); DG compares a side byte. Globals: soldier base `loc_FA958` / `loc_2F3978`; public knowledge `loc_10D860` / `loc_30C670`; difficulty `loc_22A0CC` / `loc_32C014`; sector alerted `loc_22A0CE` / `loc_2D3EBF`. Helper pairs (L): hit chance `loc_580CC` / `loc_6109C`; AP to attack `loc_56310` / `loc_5E598`; can attack `loc_584A0` / `loc_61624`; tile distance `loc_15A24` / `loc_1A8B0`; range `loc_1FD28` / `loc_284C0`.

## What ports how

- Tables: D14 radius table, D15, D12 weights.
- Small patches: D3, D4, D6, D10, D11, the D12 attitude floors, the D14 caps.
- Transplants: D1 + D2 (about 1,000 lines with network hooks to strip); full D12 and D13.
- Not portable as is: D5 and D9 (crouch), D7 and D8 (launcher, mortar), waypoint patrol.

Switch: one global byte tested at each patched site; for tables, pick the table by the flag; for transplanted routines, branch at the entry of the JA1 routine.

Recommended first batch: D10 (shot target rule, JA1 `loc_71590`), D11 (grenade discipline, `loc_717F8`), D3 (Black ordering, `loc_6EB54`), D14 (cover radius, `loc_70AD2` in `loc_70850`), D12 floors and weights (`loc_6F717`, `loc_6D1A0`), D6 (radio from Black, before `loc_6F1F7`). The offense/defense core (D1 + D2) is the largest visible gain and comes second because it is a transplant.

Not compared: Green and Yellow bodies, noise handling, seek and patrol helpers, run-away, stab, the damage estimators. Enemy stat and equipment scaling by difficulty lies outside the AI module.

## Status (2026-11-28)

First batch installed as `temp/sr-probe/windows-host/patch-ai.ps1` (run by `build-and-probe.ps1`), switch `guest_ai_enhanced` in `host-mods-ai.c` (always on since 2026-11-30, see below). It contains D10, D11, D3, D4, D6, the D12 weights and attitude floors, and D14. It builds and starts; none of the new branches has run in a fight.

Differences in the initial port:

- **D6 (radio with an enemy in sight)**: in Deadly Games this only fires while a mortar man waits for a spotter (`loc_2D3F08` != 0x28). The initial port omitted the condition. The current mortar spotter path restores the waiting-crew check and uses the team contact table for indirect fire.
- **D12 attitude 2 forced to morale 1**: with JA1's old attack thresholds, morale 1 attacks at a 10% hit chance, so these men shoot at almost anything until the offense/defense decision (D1 + D2) replaces the thresholds.

Corrections found while porting: the D14 cap is wisdom/10 (JA1 soldier byte +0x18D), not breath/10. Full life is JA1 +0x184; an inventory slot's condition is byte 2; the seen-opponent counter is JA1 +0x1D5.

## Mortar spotters in JA Plus

Deadly Games evaluates personal sight or a current team report for a mortar target at `loc_9AC00`. Its planner declines indirect fire against fewer than two contacts while the crew is above half health. The minimum range and friendly blast checks still apply. The earlier single-merc JA Plus test hit that same two-contact rule, even though both shells had loaded into reserve slots.

JA Plus already had the radio-side gate from D6. Its mortar item default was zero, so it never checked for a waiting mortar crew. The default now identifies the actual mortar, item 141. The ordinary hostile radio action updates public contacts through `loc_736BC`. The mortar planner now reads those current reports from `loc_10D860`, and a crew with only radio contacts can assess an indirect shot before choosing movement. Personal contacts, the two-contact rule, native range and action-point checks, and ammo consumption still use the existing planner and dispatcher. The Deadly Games AI is always on (see "Enhanced AI always on" below).

## Difficulty settings (2026-11-30)

Read from both listings (DG `temp/dg-listing/seg01.inc`, JA1 `temp\out\seg01.inc` before the patches); nothing was run. C = read, L = likely, U = unverified.

### Deadly Games

Deadly Games has no single difficulty. Its game setup has fourteen option bytes from `loc_32C009` (one per option, names and counts in the 20-byte table at `loc_109BF4`, texts at `loc_10CAC1`, 18 bytes each). Two are about the enemy AI:

- **AI enemy quality** `loc_32C011`, 0..4: Wimpy, Easy, Normal, Tough, Elite.
- **AI enemy count** `loc_32C010`, 0..5: No AI, Scenario, Few, Some, Many, Max.

Quality is read at ten places; each indexes a word table by the level (Wimpy..Elite):

| What | Values Wimpy..Elite | Where | Conf. |
|---|---|---|---|
| Hit chance of computer-run soldiers (byte +0x1FC = 0), in the three hit-chance routines | -10, -5, 0, +5, +10 | `loc_5E960`, `loc_5EE20`, `loc_5F170` (table `loc_105F3E`) | C |
| Radio chance in Red before the sector is alerted | 50, 65, 80, 90, 95 | `loc_96ED0` (`loc_105F52`) | C |
| Radio chance in Yellow: half of that table added to 5 x knowledge | 25, 32, 40, 45, 47 | `loc_9692C` (`loc_105F52`) | C |
| Cover search radius (then changed by attitude) | 1, 3, 5, 7, 9 | `loc_99B7C` (`loc_105F5C`) | C |
| An AI-only per-opponent value stored in soldier byte +0x1B6 (level-based, capped at 99; 0x7F when not seen; looks like interrupt priority) | -2, -1, 0, +1, +2 | `loc_9EABC` (`loc_105F48`) | L for the meaning |
| Random AI enemies: experience level = 2 x (quality - random(2)), plus random(2), kept to 1..9; every stat 35 + 5 x level + random(11) + random(10) | | `loc_3D65C` -> `loc_3D300` | C |
| Their equipment: points = 15 + 5 x (level - 4) + 3 x `loc_2D3E98` + a quality term; points pick the gun from a ten-gun list (DG 1, 2, 3, 4, 5, 10, 11, 12, 13, 14), the chance of extra items, grenades, a launcher's grenade or a mortar shell | -20, -10, 0, +10, +20 (quality minus random(2)) | `loc_3DD64` (`loc_105F34`), also for scenario soldiers at `loc_3CE4C` | C (`loc_2D3E98` not identified) |
| Wimpy only: `loc_58300` answers 0 for some entries of the 88-byte table `loc_2D7257` when `loc_30E399` is set | | `loc_58300` | U |

Count is read at five places:

- `loc_A7044`: each enemy entry of the map (70 entries, 0x84 bytes from `loc_2D40B8`) has a word at +0x14. Entries above a limit are removed (their byte in `loc_2D725E` becomes 99); entries inside the band of the setting are marked active (`loc_2D7269`). Scenario: up to 399; Few: 400..824; Some: 825..1749; Many: 1750..9999 (C). Max goes past the jump table with registers the code did not set (U).
- `loc_A7BE4`: a pair of values per count (Few 2000/500, Some 6000/1500, Many 12500/2500, Max 30000/10000, otherwise 15000/5000), +50 % in campaigns (option 0 >= 3). Meaning not traced (U).
- `loc_28C78`: with No AI, up to 8 (or 3) random entries of `loc_2D725E` get 1..5 (U).
- `loc_A8114`: with any AI and `loc_30E398` > 2, a branch that answers 2 (U).

So quality is the strength of each enemy (aim, radio, cover search, level, stats, gear), and count is how many of the map's enemy entries take part.

### The first game

The first game has one difficulty for the whole campaign, byte `loc_22A0CC`, 0..2, chosen when the game starts and read at about 45 places. The enemy AI part:

| What | Values 0..2 | Where | Conf. |
|---|---|---|---|
| Hit chance of enemies (soldier 40 and up) | -10, 0, +10 | `loc_566B0`, `loc_56CDD`, `loc_58C1D` area (`loc_95C4E`) | C |
| Radio chance in Red before the sector is alerted | 50, 80, 95 | `loc_6E7xx` (`loc_95C5A`) | C |
| Cover search radius | 3, 5, 7 | `loc_70AD2` in `loc_70850` (`loc_95C60`) | C |
| Enemy experience level | -1, 0, +1 | `loc_73DE4` area (`loc_95C54`) | C |
| An enemy value at `loc_2FDA9` | -10, 0, +10 | `loc_95C48` | L |

The rest is campaign and economy: thresholds against day and money counters (600/800/1000, 6/4/2, 4/3/2, 3/2/1, 12/10/8), chances 20/50/80 and 30/50/70, amounts 10/15/20 and 15/20/25, and a level check in an event table at `loc_95E14` (not traced).

### How the two compare

The first game's difficulty matches Deadly Games' AI quality, not the enemy count: both change enemy aim (-10/0/+10 against -10..+10), the radio chance before alert (50/80/95 against 50..95), the cover search radius (3/5/7 against 1..9) and the enemies' experience level. The first game's three steps sit inside Deadly Games' five: aim and radio match Wimpy / Normal / Elite, the cover radius matches Easy / Normal / Tough. The port already takes the cover radius from the first game's difficulty (D14).

The first game has nothing like the enemy count: how many enemies a sector has comes from the sector data and the campaign, not from an option (the event table check at `loc_95E14` was not traced). Deadly Games' count works on per-entry values in its own scenario maps, which our maps do not carry.

Decision (user, 2026-11-30): the first game's three difficulty levels stay as they are, and difficulty does not change the number of enemies. Deadly Games' quality and count options are not ported.

## Enhanced AI always on (2026-11-30)

Decision (user): the Deadly Games AI is the only enemy AI, so only one AI behaviour has to be balanced. The "Enhanced AI" toggle is gone from the settings screen, `"enhancedAi"` is no longer read from `settings.json` or `ja-settings.json` (an old value is ignored) and was removed from the shipped and regression settings files. The byte `guest_ai_enhanced` stays 1; the tests of it in the patches and hooks were left in place.
