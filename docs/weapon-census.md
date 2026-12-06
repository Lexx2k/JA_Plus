# Metavira weapon census

The current campaign has **53 distinct Colt .45 carrier slots across 17 sectors**, down from 82 stock slots. Roster A lists 44 and Roster B lists 43. There are 5 fixed Colt pickups and 7 Modified .45 carrier slots. Sector 9 went from eight and seven Colt slots in the stock rosters to 3 and 2.

The census reads all 60 sectors through the editor loader, combining the stock XRA roster and item records, designated mission item files, and the installed map overrides. A carrier has the item in either hand. Current and stock slots count a sector and enemy slot once per weapon across both templates. One slot can carry different weapons between templates. Sector 60 has no native enemy roster.

Fixed pickups include containers and loose map items. Scripted pickups are authored mission item records and may depend on the active quest. Drop slots count distinct authored reserve slots that contain that item in either roster or in an override. Reserve grenades and shells can be spent in combat. Taking a weapon into battle does not automatically make it recoverable from the corpse.

Actual deployments use a subset of roster slots and can choose inventory through the native equipment ladder based on campaign state. The tables give authored placement counts. Merc kits count profiles in the current editable merc data with that weapon in their starting equipment. Trader stock, crafting, and generated equipment add other sources.

## Firearms and launchers

| Weapon | Roster A | Roster B | Current slots | Stock slots | Fixed pickups | Scripted pickups | Drop slots | Merc kits | Carrier sectors |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| S & W .38 | 65 | 55 | 66 | 66 | 1 | 0 | 0 | 41 | 07, 10, 19, 20, 25, 28, 29, 30, 38, 39, 40, 48, 49, 50, 56, 57, 58, 59 |
| Colt .45 | 44 | 43 | 53 | 82 | 5 | 0 | 0 | 9 | 09, 10, 19, 20, 28, 29, 30, 37, 38, 39, 47, 48, 50, 56, 57, 58, 59 |
| Beretta 9mm | 33 | 39 | 46 | 58 | 2 | 0 | 3 | 5 | 08, 25, 26, 27, 28, 30, 35, 36, 37, 38, 45, 46, 47, 55, 56, 57, 58, 59 |
| M14 Rifle | 33 | 36 | 40 | 40 | 5 | 1 | 1 | 3 | 04, 05, 06, 08, 13, 14, 17, 18, 22, 24, 27, 28, 31, 33, 34, 36, 38, 41, 42, 43, 44, 51, 52, 53, 54, 55 |
| .12g Rifle | 38 | 32 | 39 | 39 | 2 | 1 | 1 | 3 | 04, 05, 06, 07, 08, 14, 15, 16, 17, 18, 24, 27, 28, 31, 32, 34, 44, 54 |
| Mod.12G Rifle | 35 | 34 | 35 | 35 | 0 | 0 | 0 | 0 | 01, 02, 03, 04, 11, 12, 13, 14, 21, 22, 23, 31, 32, 33, 34, 41, 42, 43, 44, 51, 52, 53 |
| Uzi SMG | 29 | 29 | 29 | 0 | 4 | 0 | 5 | 0 | 06, 09, 10, 19, 20, 25, 26, 27, 28, 29, 30, 36, 37, 40, 46, 47, 50, 56 |
| Modified .357 | 24 | 27 | 29 | 36 | 0 | 0 | 1 | 0 | 01, 04, 05, 08, 11, 12, 13, 21, 24, 31, 32, 33, 34, 41, 42, 43, 44, 52, 53, 54, 59 |
| .12g Shotgun | 26 | 27 | 28 | 28 | 2 | 3 | 0 | 3 | 04, 05, 07, 08, 15, 16, 17, 18, 22, 25, 26, 27, 35, 36, 45, 54, 55, 56 |
| Modified M14 | 28 | 25 | 28 | 28 | 0 | 0 | 0 | 0 | 01, 02, 03, 11, 12, 13, 21, 22, 23, 31, 32, 42, 52, 53 |
| M16 Rifle | 21 | 23 | 23 | 23 | 6 | 1 | 1 | 1 | 11, 21, 22, 31, 32, 33, 41, 42, 43, 44, 51, 52, 53 |
| .357 Magnum | 19 | 20 | 22 | 38 | 1 | 3 | 2 | 4 | 05, 06, 07, 08, 15, 16, 17, 18, 26, 27, 35, 36, 37, 45, 46, 55, 56 |
| .44 Redhawk | 22 | 22 | 22 | 0 | 2 | 0 | 4 | 0 | 06, 07, 09, 10, 16, 17, 18, 19, 20, 25, 26, 29, 30, 35, 38, 45, 55 |
| Modified 9mm | 13 | 15 | 19 | 28 | 0 | 0 | 2 | 0 | 05, 08, 12, 15, 18, 23, 24, 27, 33, 34, 41, 43, 44, 52, 54 |
| Modified M16 | 18 | 18 | 18 | 18 | 0 | 0 | 0 | 0 | 01, 02, 03, 12, 13, 21, 23, 53 |
| Mod. Uzi SMG | 11 | 11 | 11 | 0 | 0 | 0 | 0 | 0 | 04, 06, 07, 12, 14, 15, 18, 21, 23, 32, 34 |
| Mod.44 Redhawk | 10 | 10 | 10 | 0 | 0 | 0 | 0 | 0 | 01, 05, 07, 11, 14, 15, 22, 23, 27, 31 |
| Grenade Launcher | 9 | 9 | 9 | 0 | 1 | 1 | 3 | 0 | 01, 02, 05, 11, 17, 22, 31, 40, 43 |
| Modified .45 | 3 | 6 | 7 | 10 | 0 | 0 | 0 | 0 | 08, 09, 15, 24, 25, 27, 56 |
| Mortar | 6 | 6 | 6 | 0 | 0 | 0 | 2 | 0 | 01, 03, 06, 12, 15, 18 |

## Melee weapons

| Weapon | Roster A | Roster B | Current slots | Stock slots | Fixed pickups | Scripted pickups | Drop slots | Merc kits | Carrier sectors |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| Knife | 236 | 219 | 240 | 250 | 3 | 0 | 10 | 4 | 04, 05, 06, 07, 08, 09, 10, 12, 14, 15, 16, 17, 18, 19, 20, 23, 24, 25, 26, 27, 28, 29, 30, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 54, 55, 56, 57, 58, 59 |
| Combat Knife | 113 | 113 | 122 | 130 | 1 | 0 | 3 | 4 | 01, 02, 03, 04, 05, 10, 11, 12, 13, 14, 15, 19, 20, 21, 22, 23, 24, 27, 28, 31, 32, 33, 34, 35, 38, 39, 41, 42, 43, 44, 46, 48, 49, 50, 51, 52, 53, 54, 55, 57 |
| Machete | 10 | 10 | 10 | 0 | 2 | 0 | 2 | 1 | 03, 05, 11, 13, 15, 22, 24, 29, 31, 34 |
| Hedge Trimmer | 0 | 0 | 0 | 0 | 1 | 0 | 0 | 1 | — |
| Chain Saw | 0 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | — |
| Letter Opener | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 1 | — |

## Thrown weapons, mines, and explosives

| Weapon | Roster A | Roster B | Current slots | Stock slots | Fixed pickups | Scripted pickups | Drop slots | Merc kits | Carrier sectors |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| Grenade | 43 | 45 | 48 | 50 | 9 | 10 | 22 | 3 | 01, 02, 03, 07, 10, 11, 13, 14, 15, 16, 17, 18, 19, 20, 21, 24, 27, 28, 29, 30, 32, 35, 36, 37, 38, 39, 41, 42, 43, 45, 46, 48, 49, 51, 52, 53, 54, 55, 58, 59 |
| Stun Grenade | 23 | 20 | 29 | 34 | 3 | 0 | 20 | 0 | 02, 09, 11, 12, 13, 20, 21, 22, 23, 27, 31, 32, 33, 34, 36, 41, 42, 43, 44, 51, 52, 53, 54 |
| Tear Gas | 7 | 18 | 19 | 22 | 5 | 1 | 12 | 0 | 02, 03, 05, 08, 11, 13, 21, 22, 34, 41, 42, 43, 51, 53, 54, 58 |
| Mustard Gas | 0 | 8 | 8 | 8 | 1 | 1 | 6 | 0 | 04, 11, 15, 26, 32, 35, 55 |
| Mine | 0 | 0 | 0 | 0 | 276 | 2 | 0 | 0 | — |
| Explosives | 0 | 0 | 0 | 0 | 18 | 2 | 2 | 0 | — |
| Live Plastic | 0 | 0 | 0 | 0 | 11 | 0 | 0 | 0 | — |
| Rock | 0 | 0 | 0 | 0 | 9 | 0 | 0 | 1 | — |
| Plastic Explosive | 0 | 0 | 0 | 0 | 3 | 1 | 0 | 0 | — |
| Enemy Mine | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | — |
| Smoke Bomb | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | — |
| Eagle Smokeball | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | — |
| Eagle Screamer | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | — |
| Eagle Silencer | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | — |
| Eagle Dog | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | — |
| Molotov Cocktail | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | — |
| Eagle Fearball | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | — |
| Live Explosives | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | — |

## Colt .45 carrier slots by sector

| Sector | Roster A enemy slots | Roster B enemy slots |
| ---: | --- | --- |
| 09 | 1, 3, 5 | 3, 5 |
| 10 | 1, 7 | 1, 7 |
| 19 | 1, 5, 7, 8 | 1, 5, 7, 8 |
| 20 | 1, 6, 7 | 1, 6, 7 |
| 28 | 2, 6, 7 | 2, 6, 7, 8 |
| 29 | 1, 8 | 1, 3, 8 |
| 30 | 4, 6 | 2, 4, 6 |
| 37 | 3, 5, 6, 8 | 3, 6, 8 |
| 38 | 2 | 1 |
| 39 | 1, 6 | 1, 6 |
| 47 | 3, 4, 6, 8 | 3, 4, 6, 8 |
| 48 | 1, 5, 6 | 1, 5, 6 |
| 50 | 4 | 4 |
| 56 | 4, 8 | — |
| 57 | 4, 5, 6, 7, 8 | 2, 3 |
| 58 | 2, 8 | 2, 3, 5, 6, 8 |
| 59 | 4 | 4 |
