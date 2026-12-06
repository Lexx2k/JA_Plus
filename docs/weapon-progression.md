# Weapon progression

## Deadly Games reference

The shipped single-player campaign `CAMPAIGN/MAIN.CPN` contains 35 scenario records, including four alternate maps. All 35 embedded scenario checksums passed. Counts below are authored placements across those records. Alternate maps are counted individually, so the figures are exposure estimates for the supplied maps.

| Scenario numbers | Maps | Active NPC records | Uzi family in hand | Redhawk family in hand | .44 ammo stacks, drops + map |
| --- | ---: | ---: | ---: | ---: | ---: |
| 01–09 | 11 | 75 | 0 | 5 across 4 maps | 3 + 0 |
| 10–19 | 11 | 92 | 13 across 9 maps | 12 across 8 maps | 2 + 2 |
| 20–31 | 13 | 182 | 28 across 9 maps | 22 across 12 maps | 3 + 1 |

The first standard Redhawk is in `MAIN04.SCN`. The first Uzi is in `MAIN10.SCN`. The final map has four Uzis and two Redhawks when modified variants are included. The Uzi family accounts for about 14 placements per 100 active NPC records in the middle and 15 in the late group. The Redhawk family goes from about 7 to 13 and 12 per 100. The late group therefore spreads both families across more NPCs and makes greater use of modified variants. Several missions still have neither. There are also two Uzi drops, four Redhawk drops, and two ground Redhawks across the campaign. The first .44 ammo drop is in `MAIN07.SCN`, and the first ground stack is in `MAIN14.SCN`.

## Metavira

The Beretta 9mm was in the normal enemy weapon ladder at `loc_29F26` and in both or either XRA roster banks of multiple sectors. Fixed Beretta pickups were in sectors 47, 40, 28, 19, and 17. The .357 Magnum was also in the normal enemy ladder. It had fixed pickups in sectors 40, 38, and 13 and scripted items in sectors 36 and 18. Micky and A.I.M. also supply the original sidearms and their ammunition. The campaign opens in a fixed area and subsequent sector order depends on the player's route. [Sir-tech Jagged Alliance manual](https://www.mocagh.org/sir-tech/trophycase-jagged-manual.pdf)

The weapons replace selected stock sidearms in the main hand. Every replacement applies to the same numbered slot in both templates. Sector bands give a rough geographic comparison. The player can reach them in different orders.

| Sector band | Base Uzi | Modified Uzi | Base Redhawk | Modified Redhawk | Machete carriers |
| --- | ---: | ---: | ---: | ---: | ---: |
| 41–60 | 4 | 0 | 2 | 0 | 0 |
| 21–40 | 14 | 4 | 8 | 4 | 5 |
| 01–20 | 11 | 7 | 12 | 6 | 5 |
| **Total** | **29** | **11** | **22** | **10** | **10** |

The Colt .45 falls from 82 to 53 distinct stock-to-current carrier slots. The Beretta 9mm goes from 58 to 46 and the .357 Magnum from 38 to 22. The modified replacements take a mix of Modified 9mm, Modified .357, and Modified .45 slots. Their carriers have at least experience level 3 in both stock templates. The first four slots per sector now contain 27 Uzi-family, 25 Colt .45, and 20 Redhawk-family placements. Every M14 and M16 placement and assigned drop matched its pre-balance counterpart, including the modified rifles. See the [weapon census](weapon-census.md) for exact carrier sectors and counts of recoverable weapons and merc kits.

| Weapon | Base weapon recovery |
| --- | --- |
| Uzi | Crates in sectors 48, 28, and 19, a container in Sector 17, and enemy drops in sectors 47, 40, 30, 19, and 10 |
| .44 Redhawk | Container in Sector 13, a worn ground pickup in Sector 40, and enemy drops in sectors 35, 20, 18, and 10 |
| Machete | Crates in sectors 30 and 28 and enemy drops in sectors 34 and 13 |

The Uzi uses 9mm reloads. Three converted .45 carrier drops now supply 9mm in sectors 40, 28, and 10. Two existing crate stacks are now 9mm in sectors 48 and 30. The .44 cache swaps supply one reload each in sectors 29, 26, and 19, two in Sector 45, one in Sector 30, and two in Sector 17. The authored Redhawk drops in sectors 35, 20, and 18 each have one .44 reload. A Colt carrier in Sector 30 exchanged one .45 reload for one .44 reload. For an enemy carrying a base or modified Redhawk, the host matches existing .357 drops to .44 while preserving quantity and condition. The editor applies the same preview conversion.

## Melee weapons and tool caches

Six ordinary Knife hand slots become Combat Knives. Ten Combat Knife hand slots become Machetes, concentrating them among middle and late garrisons. The resulting carrier counts are 242 for the Knife, 123 for the Combat Knife, and ten for the Machete. Sector 40 retains its fixed Combat Knife crate. The Machete retains 35 damage and can cut soft vegetation. Its attack cost factor rises from 5 to 7, compared with 6 for the 30-damage Combat Knife. This gives the Combat Knife a speed advantage.

A Hedge Trimmer is in a previously empty crate in Sector 39, grid 857. A Chain Saw is in a previously empty crate in Sector 20, grid 449. The native terrain catalogue marks 36 and 43 vegetation tiles respectively within seven tiles of those crates. Both tools are worn. These are the only authored map pickups for those tools.

## Grenade launchers

In the 35 embedded Deadly Games campaign maps, eight NPCs carry a launcher across five missions. The first carrier is in mission 18, followed by one in 22, three in 24, two in 29, and one in 30. All eight have compatible grenades in their reserve slots. Five other maps contain fixed launcher pickups, the first in mission 8. The 45 loose scenarios include nine carriers across eight maps and two NPCs explicitly assigned a recoverable launcher. This informed the scarcity and ammo supply on Metavira.

Metavira has one launcher carrier each in sectors 43, 40, 31, 22, 17, 11, 5, 2, and 1. The three newest carriers already had a grenade in their secondary hand and compatible reserves. All 18 start entries for those soldiers were checked across both rosters. Sector 40 enemy 4 has two fragmentation grenades. Sector 11 enemy 1 has two stun grenades. Sector 2 enemy 3 has one tear gas grenade and one stun grenade. Sector 31 uses enemy slot 8, so that launcher needs an eight-slot deployment.

Recoverable launchers include a fixed Sector 17 crate, a Sector 43 quest crate, and drops in sectors 22, 17, and 11. Sector 17 uses Drop 4 to leave Drop 3 available for quest loot.

## Mortars

The shipped Deadly Games campaign has two equipped mortar carriers across 35 authored maps. Mission 26 supplies one shell and Mission 30 supplies two. Both pair the mortar with an Uzi-family weapon. Mission 23 has a fixed mortar pickup. The 45 loose scenarios contain one equipped carrier with one shell, in `COMBO_05.SCN`, and ten fixed mortar pickups across nine maps. These counts cover map records and exclude the trader.

Metavira has six mortar carriers, in sectors 18, 15, 12, 6, 3, and 1. Sector 18 enemy 1 and Sector 6 enemy 1 exchange a Knife for a mortar. Sector 3 enemy 3 exchanges a Combat Knife. The three new carriers get two separate shells in Drop 4 and Drop 5. Their existing main-hand rifles stay equipped. All six starts per carrier use open outdoor terrain.

Six additional shells are recoverable independently of the crews. Empty crates in sectors 19, 13, 7, and 2 hold one shell apiece. Sector 16 enemy 2 and Sector 4 enemy 2 each have a shell in Drop 4. The existing mortar weapon drops in sectors 12 and 15 provide access to the weapon.

## Windows campaign verification

Muted campaign runs used the native deployment, roster, fire, and death routines. The test harness routed the first deployment to each target sector. It placed the test actors in an open firing lane, scheduled the native AI choice, and triggered a controlled casualty for the Sector 16 drop test. The first pass confirmed ten carriers firing. A second pass recorded base Uzi and Redhawk fire and their recoverable drops in sectors 30 and 18, plus modified Redhawk and Uzi fire in sectors 31, 23, and 4. The same pass loaded the new fixed Uzi pickups and both tool crates. A follow-up loaded the Machete crates in sectors 28 and 30 and verified Machete drops with the native death routine in sectors 13 and 34. Launcher tests readied the secondary weapon before letting the AI choose and dispatch the shot. Sectors 17 and 22 each fired one stun grenade and dropped one unspent grenade alongside the launcher. Sector 17 also dropped its quest item. The broader pass confirmed base Uzi and Redhawk fire and drops in sectors 47 and 35, plus Uzi-family fire in sectors 56, 18, and 7. The new launcher carriers in sectors 40, 11, and 2 fired a fragmentation, stun, and tear gas grenade respectively. Each dropped its unspent grenade. Sector 11 also dropped the base launcher.

The initial Sector 16 test showed the stock generator clearing the assigned .357 ammo from Roster A before the equipment override ran. The Windows host now reads that ammo from the actual selected raw roster before the clear, preserves its quantity and condition, and converts it to .44. Explicit map drop edits take precedence. The repeat recorded one .44 reload at 55% condition on the ground after the Roster A enemy fired and was killed. Roster B fired and dropped no ammo. The Windows campaign checks confirmed both shells in the live inventory of each new mortar carrier and all four shell crate records. The original one-target encounter stopped at the healthy crew indirect-fire threshold. Muted follow-up checks verified fire based on spotter reports and the zero, one, and two shells spent cases. The corpse dropped two, one, and zero shells respectively. The installed Windows build loaded all 47 map overrides and closed cleanly on mute. A full campaign balance playthrough remains untested.

## Deadly Games mercenary Kit 1

Deadly Games reads Kit 1 from the first 12-byte equipment block in each 144-byte `EDT/PROF.EDT` record, at file record offset `0x6C`. The A.I.M. equipment display at `loc_2D588` multiplies the selected kit index by 12 before reading the live table. All 70 named records were checked against the current Jagged Alliance profiles. No Kit 1 has an Uzi, Redhawk, grenade launcher, mortar, or modified version of those imported firearms.

Two returning Jagged Alliance mercs have imported melee weapons in Kit 1. Reuban now starts with the Hedge Trimmer (DG item 124, JA Plus 165), replacing his Clock/Bug Detector. Hector now starts with the Machete in his secondary hand (DG 123, JA Plus 164), replacing his Combat Knife. Postie was introduced in Deadly Games and already has the Kit 1 Letter Opener in JA Plus. The change updates two equipment entries in `game/data/mercs.json`. The melee weapons require no ammunition. The muted Windows loader applied all 73 current profiles and wrote both imported weapons into the expected native equipment slots.
