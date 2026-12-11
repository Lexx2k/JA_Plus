# Savegame format

How the save files of Jagged Alliance (English GOG 1.13, our build with its patches) are laid out. Worked out on 2026-11-29 from the save routines in the SR listing and checked against all 16 saves in `game\saves`; the editor's **Savegames** tab (`editor\app\savegame-format.js`, `savegame.js`) reads and writes them this way.

## Files

| File | Written by | Holds |
| --- | --- | --- |
| `quick.sav` | `loc_2D880` (save), `loc_2C898` (load) | the tactical situation: all 48 soldier records, the campaign, the sector maps visited today, base stock, replay, Micky |
| `DAY.SAV` | `loc_4EBC8` (load `loc_4E964`) | the state at the start of the day (restart the day) |
| `OFFICE.SAV` | `loc_4EBC8` | the state in the office before the day |
| `game0.sav` | `loc_4EBC8` | campaign start (same layout as DAY.SAV) |
| `secNN.tmp` | sector exit | one sector map as left today (18,080 bytes, the same as a sector copy below) |
| `gameN\slotK\` and `legacy\slotK\` | `host-mods-saves.c` | Each campaign has three rotating quicksaves in `slot1`, `quick2`, and `quick3`, plus numbered manual saves. The rotation fills empty quicksave slots first, then replaces the oldest quicksave. Quick Load uses the newest one by publication sequence. The second and third slots use IDs 2147483646 and 2147483647 in the library pointers. Tactical saves contain the set above. Office saves contain `office.sav`. Both have a `slot.txt` record with version, kind, publication sequence, day, sector and local date/time. |

All files are plain sequences of `fwrite` blocks (`loc_75FE3` writes, `loc_758AD` reads, Watcom `fwrite(ptr, size, count, file)`). There is no header, checksum, compression or encryption. Numbers are little-endian.

The installed game keeps each campaign in its own directory directly under `game\saves`. The `working` directory holds native day and tactical files, sector caches and generated assets. Loading copies a selected slot into that working directory and resumes its office or tactical state. **Continue Game** opens the most recently saved entry across all campaigns. Older numbered slots, loose tactical saves and `game0.sav` through `game9.sav` are imported into **Legacy Games**. The importer keeps their original files and writes `campaigns-merged.txt` in the library after successful publication. The editor uses `current.txt` in the library to identify the active copy by campaign and slot.

Each numbered campaign records its local creation time in `gameN\campaign.txt` as `JA_CAMPAIGN_1 YYYY MM DD HH MM`. The picker and editor show this date and time followed by `#N`. Older campaigns use the earliest valid date among their saves. Browsing leaves those files untouched. The library's `campaign-id.txt` tracks retired campaign IDs so a later campaign cannot take a deleted campaign's number.

## Fixed part

| quick.sav | DAY.SAV | Size | Game address | Content |
| --- | --- | --- | --- | --- |
| 0x0000 | 0x0000 | 2 | `loc_229FA4` | day number (low word; the full value is in the state block) |
| — | 0x0002 | 26 | `loc_28EDFE` | zero in all saves seen |
| 0x0002 | 0x001C | 48 x 0x200 (DAY: 8 x 0x200) | `loc_FA958` | soldier records, see below |
| 0x6002 | 0x101C | 60 x 90 | `guest_profiles` | profiles 0-59 (campaign copy; same record as `EDT\NEWPROF.EDT`) |
| 0x751A | 0x2534 | 60 x 9 | `loc_22979C` | sector rows |
| 0x7736 | 0x2750 | 60 x 177 | `loc_222B74` | sector records |
| 0xA0B2 | 0x50CC | 0x356 | `loc_229FA0` | campaign state |
| 0xA408 | 0x5422 | 20 | `loc_1163B8` | |
| 0xA41C | 0x5436 | 61 | `loc_92DF0` | |
| 0xA459 | 0x5473 | 30 | `loc_92ED2` | note-read flags |
| 0xA477 … 0x14D99 | — | | | about 130 more tactical blocks (map, turn state, timers, tile effects `loc_229E24` stored packed by patch-fixes fix 2, ground items `loc_100A18` 0x6200, …). `0xC3B2` (`loc_22A46E`, u16) is the number of replay records. |
| 0x14D9A | 0x5491 | | | end of the fixed part |

The complete quick.sav block list (offset, address, size) can be regenerated from the listing: it is the order of the `call loc_75FE3` lines in `saves_game_save`.

In a tactical save, `0xC3B4` starts the `loc_229AC0` block. Its first signed dword is the opening cash before tactical income and expenses. A cash edit shifts the opening cash and the projected balance by the same amount as the current cash so the game's recalculation preserves the edit.

The fixed section stores profiles 0–59. Plus saves changed profiles 67–97 and the custom merc separately at the end of the file.

## Variable part (after the fixed part)

1. **Sector maps** (`loc_4E740`): for each sector whose record byte 169 is set (visited today), in sector order, 3,136 x 5 tile bytes and 0x960 bytes of ground items (200 x 12), exactly a `secNN.tmp`.
2. **Base stock** (`loc_51590`, read by `loc_51508`): 136 counts (`_guest_stock`, one byte per item 0-135), then one 3-byte record per piece: item, units, condition. The loader reads as many records as the counts add up to; the game writes them grouped by item number, and the editor does the same. Items 136 and up are left out here (the Micky block keeps them).
3. **Replay** (quick.sav only, `loc_2C834`): the replay count x 3 bytes.
4. **Campaign extension block.** The eight-byte marker `MICKY\x01\x00\x00` and a little-endian u32 payload length precede 16 bytes of merchant history, a u16 count and that many three-byte extended stock entries. Early Plus saves end the block there. Later saves include the 516-byte `SEL` record, followed in order by any saved patrol cursors, spent traps, blood and sneak orders. Native saves end before the extension. [Campaign reader and writer](../source/host/host-campaign-save.c)
5. **Custom merc.** Builds with this feature append a separate `JACMERC` record after the end of the declared block. The version byte is followed by four status/appearance bytes and a 90-byte profile. Version 2 appends a 64-byte voice key for a created merc. [Custom-merc record](../source/host/host-custom-campaign.c)
6. **Added A.I.M. recruits.** After the custom-merc record, `JAROSTR` plus version byte 1 and a little-endian u32 payload length introduce a list of changed profiles. Each entry is one ID byte (67–97) followed by the full 90-byte profile. The writer emits entries in ascending ID order and omits the block when all profiles match the configured defaults. Each load starts from the defaults in `NEWPROF.EDT`. Older saves can recover pending and confirmed hires from the saved team. Earlier builds can open the new files, but discard this extension when resaving. [Campaign reader and writer](../source/host/host-campaign-save.c)
7. **Cut vegetation.** After the custom-merc record and any added-recruit block, `JAVEGET`, version byte 1 and a little-endian u32 payload length precede five-byte entries. Each entry holds a zero-based sector (0–59), a little-endian u16 tile (0–3135), the original structure byte and a damage byte. Damage 255 marks a cleared plant. Entries are sorted by sector and tile. The game omits the block in campaigns with no recorded cuts. Older saves load with an empty cut history. [Vegetation reader and writer](../source/host/host-mods-weapons.c)
8. **Relation raises.** The last block: `JARELAT`, version byte 1 and a little-endian u32 payload length precede two-byte entries, one per merc who reacted to a friend being let go: merc number and flags (bit 0: the 25 % raise is in his fee, bit 1: he complains at the next end of day). The game omits the block when nobody reacted. Earlier builds stop reading at the unknown mark and drop the block when resaving. [Relation reader and writer](../source/host/host-mods-relvoices.c)

DAY.SAV and OFFICE.SAV place the same optional extensions directly after the base stock.

## Soldier record (0x200 bytes)

Slots 0-7 are the team, 8-15 sector guards, 16-39 other people, 40-47 enemies. DAY.SAV holds slots 0-7 only.

| Offset | Size | Meaning |
| --- | --- | --- |
| 0x000 | 12 x 12 | inventory, see item record; slots: 0 main hand, 1 other hand, 2 helmet, 3 eyes, 4 ears, 5 body armour, 6 vest, 7-11 pockets 1-5 |
| 0x090 | 4 | animation script pointer (made relative while saving) |
| 0x110 / 0x112 | 2 each | contract salary and effective salary after assignments that pay half |
| 0x114 | 2 | map tile (row x 56 + column) |
| 0x16E | 11 | name |
| 0x179 | 1 | profile (merc number) |
| 0x17A | 1 | slot |
| 0x17C | 1 | body picture in the inventory screen |
| 0x182 | 1 | active / on the map |
| 0x183 | 1 | health |
| 0x184 | 1 | health maximum |
| 0x185 / 0x186 / 0x188 | 1 each | bleeding, critical injury and death state |
| 0x18A | 1 | energy (100 = rested) |
| 0x18B | 1 | agility |
| 0x18C | 1 | dexterity |
| 0x18D | 1 | wisdom |
| 0x18E | 1 | medical |
| 0x18F | 1 | explosives |
| 0x190 | 1 | mechanical |
| 0x191 | 1 | marksmanship |
| 0x192 | 1 | experience level |
| 0x19C | 1 | quirk (as profile byte 47) |
| 0x1D5 | 1 | opponents in sight (portrait digit) |

Health maximum, attributes, experience and salary start as copies of the profile. The soldier record holds the current contract salary for hired mercs. The profile fee applies when hiring.

## Item record (12 bytes)

| Byte | Meaning |
| --- | --- |
| 0 | item number |
| 1 | units: 99 for a single item, rounds in a gun, pieces in a stack (up to 5); a stackable item with units above 5 (a mortar shell saved before it stacked) is made one piece when the save is loaded |
| 2 | condition, signed (negative: flagged mine and similar) |
| 3-5 | attached item: item, units, condition (a launcher's or mortar's round) |
| 6 | visibility on the ground (signed; inventory items carry 0, 1 or 2) |
| 7 | unknown, 0 |
| 8-11 | condition of pieces 2-5 of a stack |

The same record is used for ground items and in the map files (`docs\ja1-map-format.md`).

## Profile record (90 bytes)

As in `editor\app\data-format.js` and `EDT\NEWPROF.EDT`: 0 short name (10), 10 full name (30), 40 fee (u16), 42 health, 43 energy, 44 agility, 45 marksmanship, 46 wisdom, 47 quirk, 59 grudge, 60 refuses/hates now, 61 refuses to return, 62 pay owed (u16), 64 medical, 65 mechanical, 66 dexterity, 67 explosives, 68 level, 74 skill trend, 75 availability (0 free, 1-49 days away, 50 on the team), 80-89 starting equipment.

## Campaign state (0x356 bytes at `loc_229FA0`)

| Offset | Size | Meaning |
| --- | --- | --- |
| 0x04 | 4 | day (`loc_229FA4`) |
| 0x10 | 4 | price per tapped tree (`loc_229FB0`) |
| 0x24 | 4 | money (`loc_229FC4`, signed) |
| 0x28 | 4 | money after the day's balance (`loc_229FC8`, recomputed by `loc_51178`) |
| 0x54 | 4 | native wage per worker (`loc_229FF4`) |
| 0x99 | 1 | sector of the squad (`loc_22A039`, 255 in the office) |
| 0x154 | 1 | hours into the day (`loc_22A0F4`; the day ends at 12) |
| 0x155 | 1 | clock minute (`loc_22A0F5`) |
| 0x156 | 1 | clock hour, 1-12 (`loc_22A0F6`) |
| 0x157 | 4 | minutes into the day (`loc_22A0F7`) |

The clock routine is `loc_1F724` (five minutes per real-time step). Other values in the block are not named yet; the editor's hex view shows them.

## Sector rows (9 bytes, `loc_22979C + 9 x sector`)

| Byte | Meaning |
| --- | --- |
| 0 | flags; bit 0 set in every sector the team holds |
| 1 | enemies (`loc_22979D`) |
| 2 | mercs (`loc_22979E`) |
| 3 | unknown (used with the enemy count on arrival) |
| 4 | guards (`loc_2297A0`; lowered when a guard dies) |
| 5 | guards on the way (moved to byte 4 on arrival) |
| 6 | trees (`loc_2297A2`; filled from `DAT\JAGGED.DAT` at a new campaign) |
| 7 | equal to or below byte 6 in held sectors; probably trees being tapped |
| 8 | unknown |

Sector numbers are the game's own (0-59, as in `secNN.tmp`; the campaign starts in 59).

## Sector records (177 bytes, `loc_222B74 + 177 x sector`)

Bytes 0-149 hold two lists of 4-byte entries (u16 tile, two values; tile 0x0C40 = none). Bytes 150-157 are the eight places of the sector's enemy garrison (1 alive, 254 dead, 255 none; `loc_222C0A`), byte 158 the sector's quest item (`loc_222C12`), byte 169 is set when the sector's map is stored in the save (`loc_222C1D`).

## Checks

- `node editor\tools\test-savegame.mjs game\saves` reads every save, writes it unchanged (identical bytes), applies edits to money, day, clock, a stat, an item, a sector value, a profile fee and the base stock, reads them back and checks that no other byte changed (all 16 files pass).
- A quick.sav edited in the editor page (money, day, healing, a skill, a gun's condition, a pocket item, one more base-stock piece) loaded in a hidden, muted run of `game\japlus.exe` from slot 1 onto the tactical map without faults; the game's own quick save afterwards still held every edit.
