# Adding mercs and items: what the engine fixes

Survey of the recompiled game code (`temp/sr-probe/windows-host/seg01.inc`, `seg02.inc`), done 2026-11-28 by reading the listing only. Nothing was run. Line numbers are in `seg01.inc` as of that date; C = confirmed by reading the code, L = likely, U = unverified. An address is the `JA.EXE` file offset minus `0x470A4`.

Engine changes belong in patch scripts run by `build-and-probe.ps1` (it regenerates `seg01.inc` from `JA.EXE` on every run), as `patch-recipes.ps1` does for the recipe list.

## Mercs

### The id space is already used above 59

| Ids | Used for |
|---|---|
| 0-59 | A.I.M. mercs |
| 60-63 | natives |
| 64, 65, 66 | Jack (`JAC\64`, `QST\64`), Brenda (`BRE\65`), Santino (`SAN\66`); also speakers 0x40-0x42 in `loc_5F4C4..loc_5F76C`, 35736, 122530 |
| 99, 100, 101 | "none" and special speakers (82715, 98768, 79380, 66906, 56105, 33759) |

New mercs can therefore only take ids 67-98 (32 at most) unless natives and the three characters are renumbered. Ids are read as signed bytes in places (`sar eax,0x18`), which is fine below 128.

The engine has no merc count variable. "Is an A.I.M. merc" is an inline `id < 0x3c` at about 30 sites; "has a profile" is `id < 0x40`. Most other `cmp ..,0x3c` are loops over the 60 island sectors, and most `cmp ..,0x40` mean "soldier slot none".

### Sites tied to the roster size

- Profile load loop `cmp 0x40`: 59384 (`loc_379B4`), 64 x 0x5A. C
- A.I.M. previous/next: 27592-27608 (`loc_221B0`), wraps at 0x3b, skips profiles whose byte 0x2E is 0, current merc in `loc_22A044`. C. No list or sort screen found (U).
- Random picks: 24561-24581 (`loc_2011C`, random(0x50) accepted if `<0x3c`), 82699 (`loc_46548`), 98747 (`loc_50B50`). C
- Profile field validity `<0x3c`: 26850, 26862, 26954 (`loc_219CC`), 80019 (`loc_44634`), 39753 (`loc_29D54`). `<0x40`: 26963, 39661, 32004 (`loc_24D14`), 898 (L). 33740 `>=0x3c` (L).
- Soldier profile id (+0x179) class tests: 15568, 64192, 73320, 73407, 74621, 80220, 80525, 80754, 80894, 80931, 81159, 98539, 82474, 82510, 82635, 41642, 128470+128473 (`loc_62A00`, native guide 60..64), 15587, 16412. C for the pattern; the purpose of each was not read, and more may exist beyond three instructions from the load (U).

### Profile array `loc_EBB40` (64 x 0x5A, ends at `loc_ED1C0`)

- Cannot grow in place: `loc_ED1C0` is the biography text buffer, followed by live data. Relocate it; every reference is label-relative, so this is a mechanical rename in the listing. C
- Indexed field access `[reg+loc_EBBxx]`: 24581, 25033-25282, 25643-25922, 26440-26777, 27605, 38765-38802, 79328-79339, 81250, 82709-82740, 87136, 98553, 98763-98779.
- Base plus id*0x5A: 25038, 25066, 25146, 26244, 26501, 26833, 27427, 27469, 28717, 38493, 39669, 39763, 59377, 79380, 79540, 79961, 80027, 80303, 80529, 80544, 80758, 98215, 134492; 124916 uses 60+n.
- Whole-array save/load (count 0x3c): 43469, 44524, 95399, 95603.
- Fixed records (post-load fixups at 95479-95498, 97989-98010): `loc_EC3E9`, `loc_EC49D`, `loc_EC9E4`, `loc_EC9E6`.

### Other per-merc data

- `loc_955ED`: 64 bytes by profile id (used at 80104), followed directly by `loc_9562D`. Meaning U.
- `loc_10DD10`: 64 x 10 flag bytes (82255, 82398, 84445; cleared at 40215).
- `JAGGED.DAT` bytes 0-63: one byte per face id into soldier +0x1AA (37746-37760, `loc_286C4`).
- `FACES.PCX`: 11 columns, cells 28x29, x = (id % 11) * 28, y = (id / 11) * 29 (37694-37730). Ids up to 65 fill six rows; a seventh needs height 203.

### Files per merc

- Quote loader `loc_24F08` (32261): file table at `loc_24BA0` (AIM, DAY, PST, JAC, INV, SIG, QST, BRE, NAT, SAN, INT), seek = (base + quote) x size, speech archive `"%s\%d"` with folder and id.
- `AIMQUOTE.EDT`: id x 14 records of 200 bytes. `DAYQUOTE.EDT`: id x 33 x 200 (64 mercs). `PSTQUOTE.EDT`: id x 15 x 200. `BIOQUOTE.EDT`: id x 320 (`loc_234E0`).
- `NAMES\<id>`: `loc_24D14`. Portraits: `itoa(id)` as the `MAIN.DAT` entry name (`loc_28898`, `loc_28C84`, `loc_28FB8`, `loc_297D4`, `loc_299B8`). Face animation: `id < 0x1e` gives `mf1.dat`, else `mf2.dat`, entry `morf%d.pcc` (63731-63742, 134922).
- On the disc each merc has `AIM\n` (talking-head clips), `DAY\n`, `PST\n` and `NAMES\n` (about 70 voice lines). Deadly Games mercs only have about ten short sounds each (`SNDS\n`), so new mercs need borrowed or empty archives and the game must cope with missing clips. Not investigated.
- All merc portraits in both games share one palette, so Deadly Games portraits can be used unchanged and custom avatars only need converting to it. `dat\main.dat` is opened by a relative path, so a rebuilt copy can go in the overlay folder.

### Save games

Four routines with the same layout: load `loc_4E964` (95337), save `loc_4EBC8` (95560), load `loc_2C898` (43469), save `loc_2D880` (44524). Blocks: header 0x1C, 8 x 0x200 soldiers, 0x3C x 0x5A profiles, sector tables, 0x356 state, more. Only profiles 0-59 are saved. Profiles sit mid-file, so a larger count shifts everything after them and breaks old saves and `QICKSTRT.SAV`; appending the extra profiles at the end avoids that.

### Minimum change set for N extra mercs

1. Use ids 67 and up (at most 98).
2. Relocate and enlarge the profile array; raise the load loop; extend `NEWPROF.EDT` (records 64-66 become dummies).
3. Replace the `< 0x3c` merc tests with `id < 60 || 67 <= id < 67+N`, and the `< 0x40` profile tests with a has-profile test. About 30 sites, each needing the right sense. This is the largest risk.
4. A.I.M. navigation and the three random picks must cover the new range and skip 60-66.
5. Extend `loc_955ED`, `loc_10DD10` and the `JAGGED.DAT` face-byte read.
6. Data: pad and extend the quote files, add the four disc archives per merc, `MAIN.DAT` entries, `morf` entries, `FACES.PCX` rows.
7. Saves: append the extra profiles.

Unknowns: missed class tests, per-merc bitmasks, per-merc data in the soldier struct or the state block, end-game screens that loop 0-59, whether `MAIN.DAT` lookup tolerates new names.

## Items

### Tables

- Item table `loc_94DFA..loc_9545A` (136 x 12) cannot grow in place: the per-gun fire-sound table `loc_94DDC` ends where it starts and a two-byte table follows it. 113 references, all absolute, labels `loc_94DF8..loc_94E05`, forms `[r+L]` (r = id x 12) and `[r*4+L]` (r = id x 3). C
  - +0: 18623 20393 21102 22462 108670 111708 112044 112631 112964 113242 113272 113383 114223 116147 148798 148807 148826 149565 149580 149644 149658 149722 149735 150960. Dword reads giving +3: 34200 34251 34535 46158 89515 113252. `loc_94DF8` dword giving +1: 34462. Base in a register: 104436.
  - +2: 10264 10714 26757 33714 34123 35386 36289 36308 89826 100183 100911 108060 137346 137353.
  - +3: 5577 25671 27140 46163 73155 87697 89520 105523.
  - +4: 25667 27136 33861 34206 34476 35436 45958 48622 61012 66257 72830 86272 87866 87894 87938 89130 89430 89444 89850 100458 100774 100795 104213 104272 104789 105715 105749 105797 108078.
  - +5: 18612 34134 61104 90013 100929 108177 113998. +6: 73849. +7: 18615 21093 34131 86223 90010 100926 108174. +8: 34266 66520 89710. +9: 22466 63261 109392 112592 112774 113452 114242 114261 154633. +10: 6980 61141. +11: 72759.
- Weapon table `loc_94C31` (6 bytes x id, items 1-16) cannot grow in place: the string "key" follows at `loc_94C97`. 17 references: 47423 47426 48003 73142 87692 105519 (+1); 55894 108915 113574 (+0); 108722 (+2); 108940 (+3); 109302 113105 (+4); 55697 63303 154657 154955 (+5). Almost all are unguarded `id x 6` lookups.
- Stock list `loc_93DD4`: byte[136] per-item count, the only 136-sized structure found. Bounds `cmp ..,0x88`: 87513 87521 99801 99885 100029 100075 100266; `mov eax,0x88` at 100112. File I/O of 0x88 bytes: load 99769 (`loc_51508`), save 99818 (`loc_51590`), part of the save format. Followed directly by `loc_93E5C`.

### Ids that define a class

- Guns: much logic is driven by use type (+0: 0x92 fire, 0x95 throw, 0x96 stab). Hard `1..14` checks: 5573 (refill at start), 47415, 47989 (enemy kit), 63246, 87682, 105519 (load ammo: cursor item == weapon ammo, units += item +3), 109784, 113291, 113252 (jam, wear, empty), 115785 (auto-reload), 14378 (`== 14`). "Weapon `<= 16`": 18462 19252 109874 113176 147476 147543. Knives 15/16: 73283-73298 109182 109439 113558-113561.
- Per-gun side tables: `loc_94DDC + id*2` (sound; 113221, 113226, guarded by id < 17), `loc_92F00[id]` ids 0-14 (silencer; 109789, 113188), `loc_92F21[id]` id < 0x21 (110142), class word table `loc_92E66 + class*2` (55896, 113576).
- Enemy equipment ladders in code: `loc_29F26` guns {1,2,3,4,8,9,10,11}, `loc_29F2E` throwables; used by `loc_2FCE4` (47237). Enemy ammo randomiser checks 54..62 (47937).
- Slots: `loc_4A838` (89255): slot 2 helmets 35-38, slot 3 39-40, slot 4 42-43, slot 5 armour 45-48, slot 6 49-53, pockets reject 49-53.
- Pockets: `loc_4A464` (88848): pocket k is locked if the vest id is below 0x32..0x35 for k = 7..11, so any id from 53 up in the vest slot gives five pockets.
- Armour values: `loc_55500` (107226) switches: body 45-48 give 20/30/40/60, helmets 35-38 give 5/7/10/15, vest 49 gives 20. Word tables indexed by raw id with a biased base (`loc_92F3A`, `loc_92F1C`, `loc_92F1E`, `loc_92F12`), mostly unguarded: 61107-61129, 61447 61481 61624 61659 61680 61715 154676 154692 154714 154827 154846 155003 155021.
- Use-in-hand dispatcher around 114680: switch on ids 28/29, 69, 70, 73/74, 76, 77, 87/88, 93, 118, 135 (cases only skimmed).
- Others: money 111 (33783 33833 34003 89855 89904 104874 106334 108073, L), mine 17 (7012 17538 55928 66750 67565 114005), notes 89 and 90, quest item list `loc_92EB2` (32 ids, 72652), note-read flags `loc_92ED2` (saved).

### Pictures, sounds, text

- `DAT\inv.dat` is read whole into a fixed 0xD73C-byte buffer `loc_1163CC` (60063). The draw routine `loc_46750` (82926) has no count check; width follows the picture number: up to 20 is 42 px, up to 90 is 30 px, above is 16 px. `DAT\SINV.DAT` (map icons, 0x1E98 bytes at `loc_A6C48`) uses the same number. Both files are on the disc, which is not overlaid.
- The `INV\` archives are item speech, not pictures: `loc_25D20` (33686) picks `MONEY` for 111, `1_54` below 55, `55_81` below 82, else `82_135`; entry `<id>[_<n>].8`. A missing entry takes an error path (33961-33968), apparently without a crash (L).
- `INVQUOTE.EDT`: one read site (33746-33759) seeking id x 270 with no count bound, so extending the file is enough.

### Storage

Item ids are bytes everywhere seen (soldier slots, sector item list `loc_EB160` of 200 x 12, stock nodes), so ids up to 255 fit. Sign-extension hazards: 113557 (`loc_5959C`, fire: `movsx` then weapon-table index, a gun id of 128 or more indexes negatively) and 115784 (`loc_5ABE0`: any hand item of 128 or more is treated as a gun and enters reload). The scan for these was heuristic.

### Minimum change set

- Generic items: relocate the item table and retarget its 113 references; relocate or enlarge the stock list, patch its bounds and both 0x88 I/O sizes (changes the save format) or keep new items out of stock; extend `INVQUOTE.EDT`; reuse picture numbers or enlarge both picture buffers; fix 115784.
- New guns: also relocate the weapon table (17 references), patch the `1..14` and `<= 16` checks, extend the three per-gun side tables, fix 113557. Ammo needs only weapon field +1 and the enemy 54..62 check.
- New armour: patch the slot ranges, the `loc_55500` switches and every biased armour-table site.
- New blades: patch the 15/16 checks.

Unknowns: many `cmp 0xe/0x10/0x11` sites could not be classified, AI code may hold further gun-range checks, `loc_100A18` records may contain item ids, and special behaviour is dispatched by hard-coded id throughout.

## Status (2026-11-28)

Done as engine patches run by `build-and-probe.ps1`, with the larger arrays in `host-mods.c`:

- `patch-recipes.ps1`: recipe list from 82 to 128 records.
- `patch-roster.ps1` + `patch-roster.json`: mercs 67-98. The profile array, `loc_955ED`, `loc_10DD10` and the picture archive's entry table (`loc_10AD58`, 160 to 256 places) move to host arrays; the loader reads 99 profiles; 27 merc tests accept 67-98; A.I.M. previous/next runs to 98 and skips 60-66; quotes, name speech and face animation of an added merc use the merc named in profile byte 78; small faces of added mercs come from `ja-faces.bin`.

Found while doing it: the archive count field includes the header slot (entries are slots 1 to count-1, lookup at `loc_534A4`), and the directory is read into a fixed buffer whose size the caller passes (160 for `MAIN.DAT`).

Checked with a scripted run of a separate test build: an added merc shows on the A.I.M. screen with its own name, stats, portrait and biography, speaks with the borrowed lines and is hired into the team. Not done: saving the added profiles in save games, the random availability and grudge picks for added mercs, a played mission, items.
