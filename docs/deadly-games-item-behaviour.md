# Deadly Games items: what they do and what a port needs

Survey of `DG.EXE` 1.13, done 2026-11-28 by reading a recompiled listing. Nothing was run. C = confirmed by reading the code, L = likely, U = unverified.

## Listing

A full SR listing of `DG.EXE` is in `temp/dg-listing/` (`dg.asm`, `seg01.inc` with 392k lines, `seg02.inc`, the `instruction_replacements.sci` that made it work, and helper scripts `v.sh`, `fn.sh`, `funcs.txt`, `s.js`, `items.js`). It has not been assembled.

SR needed four overlap annotations of the same kind as JA1 (`loc_CFF5B`, `loc_CFF90`, `loc_EF25A`, `loc_EF2E4`) and a 16-bit real-mode sound-driver block (`loc_EFBB4..loc_EFFC4`) emitted as data.

Address mapping: code address = file offset - 0x722A4; data address = file offset - 0x632A4.

Tables: item table `loc_108F1A` (16 bytes per item), weapon table `loc_1088A6` (8 bytes per item, from item 0, all 126 items), combination table `loc_108736` (4 bytes, same format as JA1). An inventory or world item record is 13 bytes in DG against 12 in JA1: +0 item, +1 count or ammo, +2 condition, +3/+4/+5 attachment (item, count, condition), +6/+7 flags, +8 trap level.

Table bytes that were unknown: item +12 price (0xFFFF = not sold), +14 "valid mission goal" flag (`loc_6B2F2`, C), +15 shop quality tier 0-5 (`loc_BB8D0`, C). Weapon +6/+7 is one 16-bit value added into what looks like an AI threat rating (`loc_983C8`); JA1 has the same read at `seg01.inc` line 32845 (L).

## Per item

| Items | Behaviour | Evidence | Conf. | Port |
|---|---|---|---|---|
| .44 Redhawk, Mod .44, .44 ammo (5, 9, 27) | Ordinary pistols; reload matches ammo through the weapon table. Only special case: .38 ammo fits a .357. | `loc_5B6B4`, `loc_54764` | C | Data |
| Uzi, Mod Uzi (11, 15) | No burst or automatic fire found: single shots through the generic gun branch (items 1..0x13). The fire routine `loc_61D8C` was not read end to end. | `loc_63DA0` at `loc_64532` | L | Data |
| Grenade Launcher (19) | Fires its attachment as a thrown projectile (see below). | `loc_616BD`, `loc_62465`-`loc_62516`, `loc_65484`, `loc_653E4`, `loc_60EDC`, `loc_27876` | C | Small code |
| Mortar (20), Shell (32) | Own branch copied from throwing, plus a loaded check (see below). | `loc_64CBE`, `loc_61C48`, `loc_278AA` | C | Small code |
| Land Mine (44) | Use type 155; bury costs 10 action points; stepping on it detonates if condition >= 10 and random(80) < condition. Looks like JA1's mine. | `loc_64E4B`, `loc_217E0` | C | None or data |
| Boobytrap Kit (68) | Combination `[68, any, 0, 6]`; type 6 is a wildcard on the hand item (see below). | `loc_57338`, `loc_56F68`, `loc_4CFEC`, `loc_21D20` | C | New subsystem |
| BOMB 1/2, PANIC BOMB (115-117); TRIGGER 1/2, ENEMY, PANIC TRIGGER (118-121) | Map-placed pseudo-items linked by item type (see below). | `loc_21758`, `loc_440CC`, `loc_21558`, `loc_4D4A1` | C | New subsystem |
| Surveillance Camera (80) | Use type 158 appears only in the action-point cost (+5). No handler found; looks inert. | `loc_635E0`, `loc_63DA0` | U | Unknown |
| Bug Detector Radio (82) | Named "UNUSED Bug Clock" in the exe, picture 0, not sold, no code references. | data 0x10C299 | L | Skip |
| Leather Vest (53) | Armour value 2 (Kevlar 10, treated 15, Spectra 20, treated 30, Ultra 10) in the word table `loc_105FF4 + 2*item`; vest ids 0x35..0x3A are a fixed range; never loses condition. | `loc_48D40`, `loc_49277`, `loc_5BFAE` | C | Small |
| Letter Opener, Machete (122, 123) | Blades (class 4), damage 10 and 35, speed 7 and 5. The machete also cuts soft vegetation. | `loc_64A60`, `loc_43ED6` | C | Data, small code for cutting |
| Hedge Trimmer, Chain Saw (124, 125) | Use type 144 is treated like stab (150) at every site read; damage 30 and 60; own animations (0x32-0x34), a sound, and terrain cutting. | `loc_5E57C`, `loc_636CF`, `loc_26FF6`, `loc_65178`, `loc_1E3AC`, `loc_43E77`-`loc_44071` | C | Small to medium |
| Mission objects (99-113), Destroyed Item (114) | Carried only. A flagged world item that is destroyed becomes item 114 and the mission code is told. | `loc_6B2F2`, `loc_4D8F5`-`loc_4D974` | C | Needs DG's mission system |

### Grenade launcher

Loading is data: combinations `[34|35|36|37, 19, 0, 0]` attach a grenade into record bytes +3..+5. Firing with nothing attached says "Weapon not loaded!". The projectile item and condition come from the attachment, which is then cleared; the explosion follows the loaded grenade. The launcher loses 1 condition half the time. The arc is flatter than a hand throw (divisor 400 against 1000). Maximum range is item range 25 x 15 units; a 75-unit minimum is applied in the cursor range check (not seen in the attack itself). About five id checks for item 0x13.

### Mortar

The shell loads through `[32, 20, 0, 0]`. Explosion kind 3, as for live explosives. Range is a flat 100 x 15 units with no strength scaling; cursor minimum 150 units; its own accuracy coefficient in `loc_61CA8`.

In our port (2026-11-29) the shell (item 143) stacks to two (`stackSize` 2, `unitsWhenNew` 2), like a small grenade stack. A launcher or mortar always holds one round: JA1's attachment check (`loc_4A970`) only accepts a single piece of a stack, and a click on a stack picks up one piece, so loading from a stack of two leaves one. A whole stack carried on the pointer (Shift-click) is also accepted by an unloaded weapon: one piece is loaded and the rest stays on the pointer (`patch-round-stacks.ps1`, host-mods-weapons.c). Dropping a round on a loaded weapon swaps: a single round goes in and the old one is on the pointer (the game's own swap); from a stack one piece goes in and the old round joins the rest on the pointer when it is the same item, while a stack of another item is refused (the pointer could not hold both). Records written while the shell was single carry units 99; they count as one piece (maps, saves and the pointer are settled when read, the enemy reserve code reads them as one, and the map overrides were rewritten to 1).

### Boobytrap kit

Chance = (3 x stat[+0x1C6] + stat[+0x1C3]) / 4, or 0 if skill[+0x1C9] is 0 (which stats these are is a guess; +0x1C9 looks like explosives). Success writes trap level = stat[+0x1C6]/30 + skill[+0x1C9] into record byte +8; failure damages the items. On pickup, detection needs the same formula >= trap level, then "Attempt to disarm explosive?". A failed or undetected pickup explodes the item with its own explosion kind, at least a grenade. Needs the 13th record byte, which JA1's 12-byte record does not have (changes saves and maps).

### Bombs and triggers

TRIGGER 1 detonates every BOMB 1 on the map and TRIGGER 2 every BOMB 2 (`loc_440CC` scans all 0xC40 tiles). Triggers prompt "There is a switch here. Do you want to activate it?". PANIC TRIGGER detonates PANIC BOMBs (`loc_21558`). ENEMY TRIGGER raises event 0x8A; its effect was not traced. A successful disarm turns bombs into plastic explosive and triggers into a detonator. The count byte is passed as a delay or sequence parameter (not traced).

### Blade terrain cutting

Applies when the target tile holds a class-6 structure and no person. Machete: random(5) + stat/10 + health/10 + level, only where tileset hardness is below 1. Hedge trimmer: random(10) + 10 + stat/10 + 2 x level, same limit. Chain saw: random(20) + 30 + 3 x [+0x1FE], hardness below 2. Damage is applied by `loc_5FC84`.

## What ports how

- Table data alone: .44 guns and ammo, Uzis (as single-shot), letter opener and machete as stab weapons, mission objects as inert items, the land mine, and launcher and mortar loading rows.
- New code: launcher and mortar firing (loaded check, projectile from attachment, arc, minimum range); leather vest armour; use type 144 with chain saw and trimmer animation, sound and vegetation cutting; boobytrap kit (extra record byte); bombs and triggers (map-scan detonation plus scenario placement); Destroyed Item and mission goals.
- Unknown: the surveillance camera, whether the Uzi has burst logic inside `loc_61D8C`, whether minimum range is enforced beyond the cursor, ENEMY TRIGGER, the exact armour formula, whether JA1's 12-byte record already carries the attachment triple (its type-0 combinations suggest so), and whether use type 144 exists in JA1.

All of this depends on the item list being able to grow first (see `engine-expansion-survey.md`).

## Fixed item numbers (2026-11-30)

Deadly Games items no longer behave like an original item. Until now each added Deadly Games item named an original item ("behavesLike", `guest_like`), and every place where the first game decides by item number used that item's number instead. This section records what those places are, what Deadly Games does at the same place for its own item, and what replaced "behaves like". Read from both listings (JA1: `temp\out\seg01.inc` before the patches; DG: `temp/dg-listing/seg01.inc`) and checked in a test build (see the end). C = confirmed by reading the code, L = likely, U = unverified.

### Mechanism now

- `items.json`: a Deadly Games item has `"deadlyGames": <its number there>` instead of `"behavesLike"` (our items 136-167; the mapping is in `editor/tools/extract-dg-weapons.mjs`). The editor shows a **Deadly Games item** section with that number instead of **Behaves like**.
- `host-mods.c` (`settle_deadly_games`): the game's number tests still need a number per item (`ITEMCMP`, `ITEMLIKE`, `ITEMTAB` of `patch-items.ps1`). For a Deadly Games item it is worked out from the item's own data and is the first item of a group, not an item whose behaviour is taken: gun class 1/2/3 gives 1/8/9, blade 15, a non-weapon with use 149 (thrown: the mortar) 28, body armour 45 or with pockets 49, a gun's ammunition 54, anything else 67 (Steel, which appears in none of the tests; it also lends its map icon until the Deadly Games icons are drawn).
- `host-mods-weapons.c`: a Deadly Games item starts from empty defaults (no sound, no armour) and gets every value from `weapons.json`, which `extract-dg-weapons.mjs` reads from `DG.EXE`. Two new fields replace the last tests that singled out one item: `threat` and `halfBladeWear`.

### The places, and Deadly Games at each

| Place (JA1) | What it decides | Deadly Games | Result | Conf. |
|---|---|---|---|---|
| Gun tests 1..14 (about 20 places: reload, empty, jam, shot cost, enemy kit, refill, silencer wear, `loc_39FD8`, `loc_13AF7`, ...) | is the hand item a gun | its guns are 1..18 plus the launcher 19 (class tests in `loc_657A8`) | group by weapon class; the Redhawks, Uzis and the launcher are guns in both | C |
| Weapon tests up to 16, blade tests 15..16 (`loc_564F8`, `loc_56F20`, `loc_595D4`, `loc_401B4`, stab chance `loc_56A78`, ...) | weapon / blade | blades 21, 22, 122-125 (use switch `loc_6469B`: 0x15, 0x16, 0x7A-0x7D go to the stab at `loc_64A60`) | class 4 gives group 15 | C |
| Fire animation (`loc_5AF07`: item up to 7 = pistol) | pistol or rifle animation | weapon class 1 = pistol, else up to 18 = rifle (`loc_65986`-`loc_65A5B`) | class 1 gives group 1 (pistol), class 3 group 9 (rifle): same result | C |
| Item to action kind (`loc_5AB78`), use switch (`loc_5A137`), "item up to 35 or rock" (`loc_59D41`) | throw, place, use actions | mortar 20 has its own branch, a copy of throwing plus a loaded check (`loc_64CBE`); surveillance camera 80, boobytrap kit 68, mission objects 99-114 and the shell 32 fall to the default (`loc_6513F`) | the mortar (use 149) gets group 28 (grenade throw, with the existing mortar hooks on top); the others group 67, which every switch sends to the default | C |
| Pending use switch (`loc_59E56`: 69 wall probe, 73/74 kits) | delayed use | none of the Deadly Games items | group 67: default | C |
| **Camera** in the use switch (0x46 = item 70 goes to `loc_5A98F`) | the first game's camera action | DG's 35mm camera (81) has an action (`loc_65066`); the Surveillance Camera (80) has none | **was wrong**: the Surveillance Camera behaved like item 70; now group 67, no action | C |
| **Enemy rating** of a soldier (`loc_6F8DC`): gun 3 x item number, knife and rock 2, combat knife 5, use 149 15 | how dangerous the enemy finds him | the word at +6 of the weapon record of every item (`loc_983C8`, `[eax*8+loc_1088AC]`) | **was wrong** (e.g. Uzi rated as an M16: 33 instead of 13); now `threat` per item (Deadly Games' words: .44 Redhawk 12, Mod.44 14, Uzi 13, Mod. Uzi 15, launcher 30, mortar 50, shell 50, letter opener 2, machete 10, hedge trimmer 8, chain saw 15, all others 0), set on the first game's scale, see "Threat ratings" below. Original items keep the first game's rule (255) | C |
| **Blade wear** on a hit (before `loc_35499`: halved for item 16) | condition a blade loses | halved for 22 (combat knife) and 123 (machete) only (`loc_43CA2`) | `halfBladeWear` per item: machete 1, letter opener, trimmer, chain saw 0 (the trimmer and saw had borrowed 15, the machete 16; same result, now stated) | C |
| Impact loudness (`loc_5713C`, table `loc_92F21` for items up to 32) | how far a hit is heard | table `loc_106011` read only for items up to 18 (`loc_5F5xx`): blades make none | blades `hitNoise` 0 (was 1 from the knives); loudness 0 is no noise at all (`loc_727D0`: `test ecx, ecx / jz`) | C |
| Shot loudness, fire sound, reload sound | | own tables `loc_105FFC`, `loc_108EF0` | already per item (`weapons.json`) | C |
| Armour ranges 35..38 / 45..49, slot rules (`loc_4A838`-`loc_4A94F`), pockets 8-11 | where it is worn, armour points | body armour 53..58 by number, Ultra Shield 58 also in the vest place (`loc_491A9`) | Leather Vest group 45 (body), Ultra Shield group 49 (vest place). Points, wear and shown percentage per item: Leather Vest 2, never wears (`cmp ebp, 0x35`), shows 5 (first case of `loc_5D55C`); Ultra Shield 10, wear 50, shows 20 (`loc_5D630`), the same as the first game's 49, which the vest-place reads (`loc_92F1C`, `loc_92F12` at 49) still use | C |
| Enemy ammunition 54..62 (`loc_30396`) | random count for enemy ammo | ammo 23..31 | .44 Ammo is ammunition of a gun: group 54 | L (DG site not read; the range matches DG's ammo block) |
| "Weapon group" 5..7 / 14..16 (`loc_567D2`) | not an item: the target's animation state (crouched, `deadly-games-features.md`) | | not affected | C |

Host uses of `guest_like` besides the listing: `HookWpnWear` (gun test, as above), the weapon record copy (skipped for Deadly Games items), and the map icon in `host-mods-pictures.c` (left to the map icon work; Deadly Games items show the icon of their group until then).

### Threat ratings (decided 2026-11-30)

The rating is one term of the first game's threat formula, whose other terms are still the first game's (Deadly Games' formula, D13 in `deadly-games-enemy-ai.md`, is not ported), and the first game's three difficulty levels stay. So the Deadly Games weapons use the first game's scale (guns 3 x item number = 3..42, knife 2, combat knife 5, thrown items 15) instead of Deadly Games' words (about 6..20 for guns). Placed by judgement, not traced (set in `extract-dg-weapons.mjs`):

| Item | DG word | Rating | Why |
|---|---|---|---|
| .44 Redhawk | 12 | 21 | pistol with the damage of the Modified .357 (21) |
| Mod.44 Redhawk | 14 | 24 | stronger than any pistol, at the shotgun's 24 |
| Uzi SMG | 13 | 24 | between the pistols and the .12g Rifle (27) |
| Mod. Uzi SMG | 15 | 27 | level with the .12g Rifle |
| Grenade Launcher | 30 | 18 | Deadly Games' ratio to a grenade (25), on the first game's grenade 15 |
| Mortar | 50 | 45 | above the Modified M16 (42): it fires from out of sight through a spotter |
| Mortar Shell | 50 | 0 | a shell in the hand cannot be fired; Deadly Games' 50 looks like a mistake |
| Letter Opener | 2 | 2 | as the Knife |
| Machete, Hedge Trimmer | 10, 8 | 5 | as the Combat Knife |
| Chain Saw | 15 | 8 | above any knife |

The rating counts only the item in the hand, as in both games.

### Differences that stay

- Mortar Shell stacks to two (`unitsWhenNew` 2, `stackSize` 2; Deadly Games: single), a decision of 2026-11-29 (see "Mortar").
- Chain Saw and Hedge Trimmer use 144 (powered tool). They share the player stab path for attacks and AP while keeping their animation, sound and vegetation cutting. The tactical overlay draws the original cursor records from the bundled game/data/powered-tool-cursor.bin. The importer takes those records from the Deadly Games DAT/SET00.DAT cursor bank.
- Not ported, because the behaviour itself is missing rather than borrowed: the Boobytrap Kit (wildcard combination and the 13th record byte), the mission objects' goal flag and the Destroyed Item (Deadly Games' mission system). The Surveillance Camera does nothing in Deadly Games either (U, as above).

### Test

Build `build-and-probe.ps1 -NoProbe` (2026-11-30); hidden and muted runs (`JA_HIDE_DISPLAY=1`, `JA_MUTE=1`, `JA_VIRTUAL_CLOCK`) of the `combat-1` save with `JA_WEAPONS_TRACE` and `JA_TEST_HAND`:

- Groups at start, as in the list above: Redhawks 1, Uzis and launcher 9, mortar 28, .44 Ammo 54, Leather Vest 45, Ultra Shield 49, blades 15, everything else 67. (A first run showed several mission objects as ammunition: the ammunition scan had read the bytes behind the original weapon table for items 17-135; it now looks only at guns 1..14 and added items.)
- Enemy rating in the enemies' turns (`combat-fight`, Jimmy holding the item): .44 Redhawk counted 12, Uzi 13, Machete 10; the enemies' own original items went by the first game's rule. The Redhawk and Uzi fired with their own sounds (`44`, `uzi`).
- After the ratings moved to the first game's scale ("Threat ratings" above): the enemies rated Jimmy's .44 Redhawk 21 and the Mortar 45 in the same runs.
- Blade wear: not reached in a run. Enemies given a machete or letter opener (soldiers 40, 41) kept to cover for 55 turns and never stabbed, and Jimmy could not get close enough in a scripted run. The patched place was read in the built listing (`HOST_HOOK HookWpnBladeWear` / `jz loc_35499` before the halving).
- The Surveillance Camera's missing use action was not run; it follows from the use switch (C).
- Editor: `items.json` read and written again through `data-format.js` gives the same 32 entries; an ordinary added item still writes `behavesLike`. The editor page itself was not opened.
