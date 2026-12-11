# Merc quirks and relations: first game and Deadly Games

Study of 2026-11-28, done by reading the listings: our game `temp\sr-probe\windows-host\seg01.inc` (all patches applied; labels `loc_X` = `JA.EXE` offset - 0x470A4) and Deadly Games `temp\dg-listing\seg01.inc` (labels `loc_X` of `DG.EXE`). C = confirmed by reading the code, L = likely, U = the purpose is not certain. The port is `patch-quirks.ps1` + `host-mods-quirks.c` (see the end).

## Where the values live

| Value | Our profile (90 bytes, `_guest_profiles` + id x 0x5A) | DG file `PROF.EDT` (144) | DG memory (`loc_2D40B8` + id x 0x84 = file - 12) | Our soldier (0x200, `loc_FA958`) | DG soldier (0x200, `loc_2F8978`) |
|---|---|---|---|---|---|
| quirk | 47 (0x2F) | 89 | 0x4D | +0x19C | +0x182 |
| skill trend | 74 | 88 | 0x4C | +0x19B | +0x181 |
| comes to hate | 58 (0x3A) | 99 | 0x57 | | |
| refuses to join / hates now | 60 (0x3C) | 100 | 0x58 | | |
| likes | 79 (0x4F, new) | 98 | 0x56 | | |
| quits at deaths, turnover, non-payment | 54, 55, 57 | 95, 96, 97 | 0x53-0x55 (101 = never) | | |
| min. hit rate before a psycho quits | none | 94 | 0x52 | | |
| profile id, slot, life, item in slot 5 | | | | +0x179, +0x17A, +0x183, +0x3C | +0x175, +0x176, +0x1AB, +0x41 (13-byte slots) |

The profile is copied into the soldier by `loc_21B74` (DG `loc_2DAB4`). DG keeps per-merc campaign state in `loc_2D7238` (0x58 bytes per merc) and per-slot mission counters in `loc_2F1FD8` (0xA4 per slot: `FDA` kills, `FDC` turns or shots, L).

Byte 90-93 (DG 0x4E-0x51) drive DG's A.I.M. availability and mission requirements (`loc_2B984`, `loc_2Bxxx`, `loc_36xxx`); 101 (0x59) and 102 (0x5A) are mission counts used when a merc leaves (`loc_589A4`); 103 (0x5B) is a like or dislike of women (1 = -15, 2 = +15 against a woman, the target's DG byte 76 = 1). None of these exists in our profile.

## Safety of quirks 9 and 10 in our game (before any patch)

Safe. Every read of the quirk is a compare with one constant, except one jump table: `loc_2B42E` (attitude of a merc under computer control) does `sub al, 2 / cmp al, 6 / ja loc_2B45E` before `jmp [eax*4+loc_2B364]` (7 entries, quirks 2-8), so 9 and 10 (and 0, 1) take the default branch (attitude random 0-5). No array is indexed by the quirk; `loc_21DB8`'s table (`loc_21D98`) is indexed by the skill number, not the quirk. Deadly Games' own tables (`loc_2B944`, `loc_2B964`) are bounded the same way (`dec al / cmp al, 7 / ja`).

## Quirks

| Value | Who (ours) | Our game (JA1) | Deadly Games | Status in our game |
|---|---|---|---|---|
| 0 | most | none | none | |
| 1 | Gary, Beth, Bud, Ears, Hurl, Weasel, Lance, Carp, Leon, Buzz | skips one daily test in `loc_44740` (per-merc byte `guest_merc_bytes` x fee against `loc_4458C`; U: never asks for more money); while alive on the team the routine around line 81276 calls `loc_44E7C` for his slot (U) | counts and finds such mercs on the team (`loc_36FE9`, `loc_37028`), +25 / 75 in the A.I.M. availability rolls (`loc_2B984`) | unchanged (same code) |
| 2 | Larry, Moses, Bernie, Pops, Kaboom | random episodes: 1 in 15 per check when counter +0x1AF passes 15 (5 in one mode), plays animation 0x0D and costs random action points (`loc_1A7A1`) (U: addict / fits) | same, plus a 1 in 20 line 13 (`loc_2129E` area) | unchanged |
| 3 | Screw, Reuban, Fidel, Leech, Skitz, Malice, Postie | psycho: joins although the merc he refuses is on the team (`loc_2069B`, hire with line 7), kills that teammate the next day (`loc_43FAD` area), is never given grudges by others (`loc_46548`, `loc_50B50`), -10 in the noise roll (`loc_19A6C`), keeps shooting (`loc_1C778`, `loc_1DED2`), does not object (field line 8) when ordered to shoot a teammate (`loc_5ACF1`) | same sites (`loc_205CC`, `loc_24E8C`, `loc_27086`, `loc_49CF2`, `loc_5F690`), never complains while the merc he hates is on the team (`loc_8864C`); quits when his hit rate drops below byte 94 after 20 turns (`loc_8864C`) | unchanged; the hit-rate quit is not ported (needs a kill counter and byte 94) |
| 4 | Speck | says line 4 once when `loc_1AAF0` (L: enemies in sight) passes 5 (`loc_1C2xx`) | same (`loc_2473F` area), plus +2 in an AI weight (`loc_49E6F`), a target exception (`loc_383D1`), -15 / 15 in A.I.M. availability | unchanged |
| 5 | Hitman, Turtle, Sparky, It | poor swimmer: swimming costs 5x (`loc_32B8D`), drowning damage doubled (`loc_384C1`) | same (`loc_41073`), plus its DG-only visibility rating / 3 (`loc_1ABD3`) | unchanged |
| 6 | Needle, Eli, Wally | a chance in `loc_62C3A` is divided by 5 for event 8 (U) | same (`loc_8A4DA`) | unchanged |
| 7 | natives, Hector | jungle native: movement time in some terrain / 5 (`loc_32B57`); no record complaints (`loc_44740`); enemies' grudge picks skip them | chance x3 in `loc_22CB0` (U, DG-only action), else the same | unchanged |
| 8 | Biff | pacifist: complains (3) and leaves once he has killed (+0x1D9 > 0, `loc_44634`); his wisdom is set to 0 when he leaves after a kill (`loc_44BA3`) | same: leaves (13) when his kill counter is above 0 and marks the profile (`loc_8864C`), uses other lines (`loc_4AE62`, `loc_4B965`), -25 / 5 in A.I.M. availability | unchanged |
| 9 | Mouse (DG also: Snake, Elroy, Magic) | not known: no effect | quiet: +25 to the noise-avoid value when moving (`loc_205CC`); 3 levels less in its visibility rating for animation 0x16 (`loc_1AC37`) | **ported**: +25 in `loc_19A6C`; the rating does not exist in our game |
| 10 | Nails | not known: no effect | keeps his vest: will not take item 53 (Leather Vest) off slot 5 and says line 38 (`loc_55F66`, `loc_5BFAE`); keeps slot 5 when he drops everything (`loc_59B9C`) | **ported** (item 144, line 14 "hands off") |

Deadly Games gave quirk 9 to three mercs of the first game: Snake (33), Elroy (43), Magic (51); all other shared mercs keep their quirk. Our `mercs.json` still has 0 for them.

## Relations

| Relation | Our game (JA1) | Deadly Games | Status |
|---|---|---|---|
| refuses (60 / DG 100) | hire check `loc_219CC` refusal 8 when he is on the team (psycho hires anyway, `loc_2069B`); daily `loc_43F..`: becomes comes-to-hate, next day psycho kills him, others leave; protects him from grudge picks | the same (`loc_2D674` 7, `loc_2A1F8`, `loc_88BAC`, `loc_89E60`); value 100 = any of Gary, Larry, Sparky (`loc_58BBC`); +20 to hit him (`loc_5E880`); line 38 when he is seen on the other side (`loc_654A8`, multiplayer) | group 100 **ported** (hire and daily tests); +20 **ported**; the sighting line is DG-only |
| comes to hate (58 / DG 99) | once that merc is on the team: speaks "wants him gone" (PST 6) and copies him into refuses (`loc_44B..`, line 80920) | the same (`loc_88BAC`) | unchanged (same code) |
| grudges (59, 76, 77) | set while playing (`loc_46548`, `loc_50B50`), refusals 7, 13, 6 and complaint 5 | DG keeps refusals in `loc_2D7238` | unchanged |
| likes (79 / DG 98) | not in the game | hire: a refusal for his record becomes a yes with A.I.M. line 15 when the liked merc is on the team (`loc_2D674`, `loc_2C343`); complaints for the record are not made while he is on the team (`loc_8864C`); -20 to hit him (`loc_5E880`); when he dies, teammates who like him say line 11 (`loc_4BA5F`) and their price goes up 25 % with complaint 3 / 4 (`loc_58CA4`, `loc_88F98`) | hire, complaints, -20 **ported**; the death reaction is not ported |

Hit modifier (DG `loc_5E880`, used by gun `loc_5E960`, knife `loc_5EE20` and throw `loc_5F170`): only merc against merc; +20 if the target is the merc he refuses / hates now, else -20 if it is the merc he likes, then -15 / +15 by byte 103 against a woman.

## The port (patch-quirks.ps1, host-mods-quirks.c)

| Site (ours) | DG | Change |
|---|---|---|
| `loc_19A6C` | `loc_205CC` | quirk 9: noise-avoid value +25 |
| `loc_52150` | `loc_59B9C` | quirk 10: slot 5 is not dropped |
| `loc_497AB`, `loc_54317` | `loc_55F66`, `loc_5BFAE` | quirk 10 with `guest_quirk_vest_item` (144) in slot 5: the swap is refused, field line 14 |
| `loc_219CC` (`loc_21AD0`) | `loc_2D674` | refusal 1-5 becomes a yes when the liked merc is alive on the team; 8 and 6 still checked |
| `loc_44634` | `loc_8864C` | record complaints 1-4 skipped while the liked merc is alive on the team |
| `loc_56630`, `loc_56A78` | `loc_5E880` | +20 / -20 merc against merc |
| 4 calls of `loc_50AC0` on refuses / comes-to-hate | `loc_58BBC` | 100 = Gary, Larry, Sparky |

Likes are read from `guest_likes`, filled at start from byte 79 of the `NEWPROF.EDT` the game loads, because the original file and old save games hold 0 there (which would mean "likes Needle").

Not ported, and why:

- Liked merc dies: needs a hook in the death handling and a line the first game does not have (DG `DAY.EDT` line 11 of each merc). The price rise is DG's bidding economy; the closest faithful handling is a complaint the next day (code 1, deaths) for each teammate who liked him.
- Psycho quits for a low hit rate (byte 94): needs the profile byte (free bytes are 51, 52, 69-71) and a per-mission kill and turn counter.
- Women modifier (bytes 76 and 103): needs two new profile values.
- A.I.M. availability with quirk weights (`loc_2B984`), mission counts (101, 102), sighting lines for enemy mercs (`loc_654A8`), the visibility rating (`loc_1AA30`): DG-only systems.
- Throw chance (`loc_5F170`): the first game's throw routine was not located.

Checked by running a test build (all current patches plus this one, `JA_QUIRK_LOG=1`):

- A.I.M., new game: Gary given "needs 5 days" and "likes Sam" in a test copy of `mercs.json`. Gary alone refuses (his line 1); after hiring Sam, Gary joins with his normal acceptance and the log says `merc 1 would refuse (reason 1) but likes merc 2 on the team: joins`. Leon (refuses 100) then refuses with his refusal line 8, log `group 100 (Gary, Larry, Sparky): 1 of them on the team`.
- Combat save with the soldier bytes changed: Jimmy with quirk 10 and item 144 in slot 5: clicking the body-armour box leaves the vest in place and he says his field line 14; the log names the refusal. Picking up his goggles still works. Jimmy with quirk 9 walking: `merc 5 (slot 0) moves quietly, noise-avoid skill 71 (+25)` per step.
- Not run: the complaint path, the +20 / -20 hit modifier, the drop-all path and the daily group-100 path.

## Relation lines and the "liked merc" reactions (patch-relvoices.ps1, host-mods-relvoices.c)

What Deadly Games actually does (read from DG.EXE):

- **Joins for his friend**: `loc_2D674` returns 15 when his fee demand is above the fee (the record-based refusals) and the liked merc is alive on the team; `loc_2C343` hires him with A.I.M. line 15.
- **Liked merc dies**: in the death handler `loc_4B650` (loop at `loc_4BA5F`), every member of the dead merc's team who is on the team, present, not out, not dying, has 15 life or more and likes the dead merc gets field line 11 queued with `loc_21FB8` (5000 ms later). **Death changes no pay.**
- **The 25 % comes from firing, not death**: `loc_589A4` (a merc let go) checks his byte 102 against missions served (101 = always). If he was let go too early he refuses to return (`loc_2D7238` +0x27), and `loc_58CA4` flags every merc who likes him: 2 = on the team at the time, 1 = not. `loc_88F98` (his fee demand) adds 25 % of the base fee while the flag is set. For a merc on the team this makes him complain (reasons 3 / 4, `loc_8864C`) until a raise covers it. A merc not on the team asks the higher fee at A.I.M.; Deadly Games offers only the base fee, so he refuses with A.I.M. line 4 or 5.

The port:

| | Deadly Games | Our game |
|---|---|---|
| Line slot | A.I.M. 15, field 11 | new kind 11 "REL" in `loc_24F08`: `EDT\RELQUOTE.EDT` (4 records per merc), archive `REL\<merc>`, entry `<merc>REL<line>.8`; rel 0 = joins for friend, rel 1 = friend died, 2-3 free. AIM/DAY/PST keep 14/33/15 |
| Joins for friend | code 15, line 15 | quirks L1 sets `guest_rel_join`; `loc_22014` says rel 0 instead of line 10 when he has it (exact) |
| Who reacts to a death | team, present, not out, not dying, life ≥ 15, likes him | on the team (+0x182), not dying (+0x188), life ≥ 15, likes him, has rel 1. "Present" and "not out" have no identified counterpart and are dropped (adapted) |
| When the line is spoken | queued, 5000 ms | queued with the game's own queue `loc_1B2A4` (DG `loc_21FB8`), delay 0 like the game's other queued lines (adapted) |
| Trigger for the 25 % | let go before byte 102 missions → refuses to return | let go and takes offence: the place where `loc_5097C` sets profile byte 61 "refuses to return" (the game's own rule, soldier +0x19D = 0); our profile has no byte 102 (adapted) |
| 25 % | +25 % of the base fee to the demand while the flag is set | profile fee +25 % once per merc and campaign (exact amount; the "once" flag is saved, see `savegame-format.md`). A liker on the team also gets it on his contract salary (soldier +0x110), because the game copies that over the profile fee at every end of day (`loc_65B40`) |
| Liker on the team | complains (3 / 4) until paid | complains once at the next end of day with the game's complaint 2 (turnover) and its own raise talk; the raise asked follows the game's raise rules, not exactly 25 % (adapted) |
| Liker not on the team | refuses at A.I.M. (lines 4 / 5) | hires at the 25 % higher fee (adapted: our A.I.M. hires at the profile fee) |

Recordings (Deadly Games disc `AIM\<n>`, `DAY\<n>_B`). Line 11 is recorded for every merc who likes someone. Line 15 is recorded for all of them except Gary, Bud, Fidel, Hurl, Lance, Eli, Kaboom, Carp, Malice, Postie, Leon and Buzz (Deadly Games has only a "Member n Bug 15" placeholder). Those twelve have generated texts in `voices\generated-lines.json` (kind `rel`, source `generated`), shown as text with silence until a voice is made. Hamous (native 61) likes Hector but has no line 15 (natives are not hired at A.I.M.). `editor\tools\extract-dg-relations-voices.mjs` writes the `rel/` recordings and the `RelationSubtitles` package in each voice set's `stringtable.xml`.

Checked by running (test build, `JA_QUIRK_LOG=1`, logging copy of host-audio.c):

- **A.I.M., first hire:** Buzz joins.
- **A.I.M., Leon alone:** refuses (original line).
- **A.I.M., Sam:** joins with his original line 10.
- **A.I.M., Smoke** (likes nobody): refuses as before.
- **A.I.M., Lynx** (needs 119, likes Buzz): joins with "Okay... But if Buzz wasn't on your team, I wouldn't be going." The stream was 84040 bytes with byte sum 10750385, the same as `voices\9\rel\00 joins for friend.wav`.
- **A.I.M., Leon after Sam:** joins with his generated text and silence (stream bytes all 128).
- **Combat save, test hook kills Wolf** (Fidel set to like Wolf): Fidel says his rel 1 (72750 bytes, sum 9320868, the same as his WAV) with its text on screen.
- **Test hook reports Bob let go with offence:** Bud (not on the team) fee 1100 → 1375; Hector (on the team) gets a pending complaint. `loc_44634` then returns 2 for him once, and 0 the next time.
- **Not run:** the real dismissal path through the map screen's FIRE menu, and the end-of-day complaint dialog on screen.

Lines the port could use (Deadly Games `EDT\DAY.EDT`, 44 lines per merc, and `AIM.EDT`, 33 per merc): Nails DAY 38 "Don't even think about it!" (vest; the port uses field line 14 for now); DAY 11 of every merc with a liked merc (death reaction); AIM 15 of every merc with a liked merc ("joins because X is there"; the port plays the normal acceptance).
