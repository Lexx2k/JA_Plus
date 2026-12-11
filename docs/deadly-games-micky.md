# Micky the arms dealer: how he works in Deadly Games, and a concept for our game

Study done 2026-11-28 by reading the recompiled listing of `DG.EXE` 1.13 (`temp\dg-listing\seg01.inc`), the Deadly Games data files (`D:\Games\Jagged Alliance - DG`, including the CD image `jadg.gog`) and our game's listing (`temp\sr-probe\windows-host\seg01.inc`). Nothing was run and nothing was implemented. C = confirmed by reading the code or the file, L = likely, U = unverified.

Addresses: DG code and data labels are `loc_XXXXX` in the DG listing (data address = `DG.EXE` file offset - 0x632A4). JA1 labels are in our listing (address = `JA.EXE` file offset - 0x470A4). Line numbers are of the listings as of this date. `random(n)` is DG `loc_5B004`, a number from 0 to n-1.

## 1. Summary

- Micky is **not a shop with a price list**. Before a mission he may turn up with **one lot of 2 to 6 item types for one asking price**; the player answers with **one bid** (any amount), and Micky accepts or refuses it after 10-20 seconds. A hidden second customer can outbid the player, which starts another round at a higher price. (JA Plus: only with the `mickyHaggling` setting on; with it off, the default, there is no second customer and a bid at his price buys the lot at once.) Separately, Micky **buys** single items from the player, with real haggling.
- He comes with **85 % chance before every mission except the first** of a single-player game. There is no announcement: his panel opens by itself when the mission preparation screen opens.
- Stock, quantities, condition and prices come from a 64-row table and a price field in DG's item table. What he *says* about the condition is often better than the truth.
- His panel art uses exactly the palette of our map screen (`MAP.PCC`), and his portrait uses the palette of our merc portraits, so the art can be shown on our map screen unchanged.
- Our game already contains the same library routines for nearly everything he needs (picture loading, text, quote loading with `$AMOUNT$` replacement, spoken lines in A/B halves, spoken dollar amounts, base stock). It has **no item prices** at all; they have to come from data.

## 2. How Micky works in Deadly Games

### 2.1 When and where he appears

| Point | Finding | Evidence | Conf. |
|---|---|---|---|
| Screen | The mission preparation screen (team inventory before the mission), routine `loc_54764`. The offer is created when the screen is entered for a new mission (`call loc_BB474`, line 105784) and shown from the screen's loop (`cmp byte [loc_32C10E],0 / call loc_BD37C`, lines 105912-105918). | lines 105754-105919 | C |
| Chance | `loc_BB474`, lines 275617-275644. Single player: 0 % before the first mission (`loc_2D3E98` = missions played = 0), **85 %** before every later one. Multiplayer (`loc_30E399` set): 42 % before the first, 85 % later. One roll per mission. | `mov dl,0x55` / `mov dl,0x2a` / `random(100) < dl` | C |
| Campaign or single mission | The roll is the same in every game mode. A single scenario is always "mission 0", so in single player he never comes there; in practice he is a campaign character. | same | C |
| Other state | Nothing else changes the odds: not money, not difficulty, not earlier purchases. | whole of `loc_BB474` read | C |
| How often | At most once per mission, one lot. | | C |
| Buying service | When he comes, a second roll with the same 85 % decides whether he also **buys** from the player during this preparation (`loc_2D3F0A`). In a campaign he never buys before the player has met him once (`loc_2D3EF4` = 0): "Micky is unavailable. Try again next mission." | lines 275649-275653, 282682-282700 | C |
| Announcement | None. The panel `MICK.PCC` opens over the screen and he starts talking (text in the panel, speech, moving face). | `loc_BD37C` | C |
| Blocking | While a bid is undecided the mission cannot start: "Can't start the mission until you've heard back from Micky!" | line 106297 | C |

### 2.2 The lot

All in `loc_BB474` (886 instructions). The result is the 34-byte offer record `loc_32C10E`:

| Offset | Label | Meaning |
|---|---|---|
| 0 | `loc_32C10E` | 1 = Micky has an offer this mission |
| 1 | `loc_32C10F` | true condition class 1-5 |
| 2 | `loc_32C110` | condition class Micky prices by |
| 3 | `loc_32C111` | condition class Micky claims |
| 4 | `loc_32C112` | number of lines in the lot (up to 6) |
| 5 | `loc_32C113` | firmness 0-3 (see 2.3) |
| 6 | `loc_32C114` | number of lines with shop tier 4 or 5 |
| 7 | `loc_32C115` | insult threshold, % of the asking price |
| 8, 10, 12 | `loc_32C116/118/11A` | true value, Micky's valuation, **asking price** (16-bit each) |
| 14 | `loc_32C11C` | reserve: lowest bid he accepts |
| 16 | `loc_32C11E` | 6 lines of 3 bytes: item, condition, quantity |

Steps, in order (C unless marked):

1. **His own stock thins out**: 5 x (number of players) times, a random item; if Micky holds some of it (`loc_32C130`, a count per item of what players sold him), 1 to all of them are removed ("other customers bought them").
2. **Condition classes**. True class: random(100) of 90+ gives 5, 50+ gives 4, 20+ gives 3, 5+ gives 2, else 1. Priced class: same as true (95 %), one better (3 %), one worse (2 %). Claimed class: same as priced (70 %), one better (20 %), two better (10 %). A class becomes a condition by `loc_BCF88`: 1 = 1-30 %, 2 = 31-60, 3 = 61-80, 4 = 81-95, 5 = 96-100.
3. **Number of item types**: random(100) of 95+ gives 2, 50+ gives 3, 25+ gives 4, else 5.
4. **Price ceiling per item, by campaign progress** (single-player campaign only; elsewhere no ceiling). Scripted campaign (`loc_2D3EF9`): by mission number (`loc_2D3E9A`) up to 1 / 2 / 3 / 4 / 5 / 7 / 10 / 15 / 20 / 25: $100 / 150 / 200 / 250 / 300 / 400 / 500 / 1000 / 1500 / 2500, then none. Generated campaign: by mission number x 100 / campaign length (`loc_2D3E9C`; an endless campaign counts as 20) up to 10 / 20 / ... / 90 %: $100 / 150 / 200 / 250 / 300 / 400 / 500 / 1000 / 2000, then none.
5. **"Premium lot" flag**: in a single-player campaign 50 % once the ceiling is $250 or more (or gone), never below that; outside the single-player campaign always. In a premium lot every line except the last must be an item of shop tier 4 or 5.
6. **Picking each line**: a random category (3 categories, equal chance), then a random row of that category in the shop table `loc_1099C9` (64 rows of 2 bytes: item, quantity rule; categories are rows 0-18, 19-43, 44-63, see 2.6). Rows whose item has no price are skipped. The pick is repeated when it breaks the premium rule, costs more than the ceiling, or (for rows with quantity rule 1 or 2) repeats an item already in the lot.
7. **Quantity** (`loc_BB3D0`): rule 0 = 1; rule 1 = 1 to the item's stack size (item byte +4); rule 2 (ammunition) = 5, 10, 15, 20 or 25.
8. **Ammunition thrown in**: for each picked line, while fewer than 6 lines: a gun (items 1-22, 122+) adds its ammunition item from the weapon table with 75 % chance; explosives (40, 41) add a detonator (39) with 75 % chance. Quantity by the ammunition's own rule.
9. **Prices**. Per line: base = quantity x item price (item table `loc_108F1A`, 16 bytes per item, price at +12, 0xFFFF = never sold). If Micky holds stock of that item, base is cut by (stock x 10 / price class) %, at most to 20 % (`loc_BCF30`: class 1 for $1000+, 2 for $500+, 3 for $250+, 4 for $100+, else 5). Then three sums: base x condition % with the true, the priced and the claimed condition (a condition below 20 counts as 20; items without a condition value count as 100). Lines are sorted by true value, highest first.
10. **Firmness and reserve**. If the asking price is above his valuation: 15 % firm (3), 40 % mode 2, 30 % mode 1, 15 % soft (0); if not: 75 % firm, 25 % soft. Insult threshold = 30-60 % in steps of 5. Reserve: soft = 50-89 % of his valuation; mode 1 = his valuation; mode 2 = between valuation and asking price; firm = asking price.
11. All four amounts are rounded (`loc_376A8`: to 5 below $500, 10 below $1000, 25 below $2500, 50 below $5000, 100 below $10000, else 500), minimum $5. The rounding is what makes every amount speakable (2.5).

Not involved: the player's money (it only limits the bid), difficulty, team size, what the team already owns.

### 2.3 Bidding

| Step | What happens | Routine | Conf. |
|---|---|---|---|
| Presentation | Panel opens; four lines of talk: greeting, size of the lot, claimed condition, asking price. The lot is listed in the panel (picture, name, "x n"). | `loc_BD37C`, `loc_BCFD8`, `loc_BAF14` | C |
| Bid entry | An amount field starting at min(asking price, cash). Left/right arrows change it by the rounding step, between 0 and the player's cash. OFFER or Enter sends it; CANCEL or Esc means no bid. | `loc_BC994`, amount widget `loc_374DC` | C |
| First reaction | By bid as % of the asking price (`loc_BD20C`): no bid; below the insult threshold ("ya thievin' bastard", bid refused at once); below 100; exactly 100; up to 125; above 125. A valid bid is taken from the player's cash and held (`loc_2D3E70`). | `loc_BD20C` | C |
| Waiting | "I be in touch": 10-20 s on a timer (`loc_2D3E80`), ticked from the screen loop through `loc_2A72C` -> `loc_BCE70`. | `loc_BC044` end | C (unit of the timer L) |
| Rival | Chance = 100 - (price to beat x 100 / true value) / 2, in %, so 50 % when Micky's reserve equals the true value and 0 % at twice the true value. The price to beat is the reserve in round one, later the leading bid plus the increment. The rival bids that price plus up to the same percentage on top. | `loc_BC044`, lines 276761-276888 | C |
| Decision, no rival | Bid at or above the reserve: sold. Below: refused, money back. | `loc_BC044`, `loc_BC440` | C |
| Another round | If the rival leads or ties: after 5-10 s Micky names the leading bid and a new minimum = leading bid + increment (half the gap to the second bid, at least 10 %, at most 25 % of the leading bid). The player's held money is returned and he bids again or drops out. Repeats until one side stops. | `loc_BCAD8` | C |
| Delivery | Each unit becomes an inventory record (item, true condition) and is added to the **inventory pool** at once: "The items you've purchased have been added to your inventory pool". | `loc_BC440` lines 277352-277404 (`loc_5B200`, `loc_59764`) | C |
| Afterwards | The deal is classed by price against the true value: 25 % or more below = bargain, 25 % or more above = overpaid, else fair. The class goes into a 10-entry history (`loc_2D3D2A`, counter `loc_2D3EF4`) that picks his greeting next time; a merc may comment on a bargain or a bad deal. Micky's own stock of the sold items is reduced. | `loc_BC440` | C |

In multiplayer the same code runs an auction between up to four players plus the rival (network messages 0x22, 0x58, 0x59, 0x5F, 0x60, 0x61 through `loc_A0B12`). That part is not needed for our game.

### 2.4 Selling to Micky

Routines `loc_BFCA8` (713 instructions), `loc_BFA38`, `loc_BFB8C`, `loc_BF4D0`, `loc_BF6B4`, `loc_BF9A4`, `loc_BFC54`. Read in outline, not line by line (L where not marked).

- **How**: on the preparation screen, with an item on the cursor (`loc_32C1C8`), click Micky's spot (calls at lines 106128 and 107647). C
- **Refused**: while a bid is pending ("Micky is quite busy at this time..."); items without a price; damaged below 10 %; items with something attached or a vest with filled pockets (he wants it "one piece at a time"); items he has no demand for this mission. C
- **Demand** (`loc_BF4D0`, rolled per mission for every priced item, stored in `loc_2D3D34`): 20 % no demand; otherwise 75-125 % the first time, later the old value +/-25, kept within 50-200 %. C
- **His valuation** (`loc_BFA38`): per unit, price x max(75 - glut, 10) % x condition % x demand %, where glut = (units he already holds + units in this sale) x 10 / price class; 10 % off in one further case (line 205 of his text: the gun is jammed). Rounded as above.
- **Haggling** (in Plus, Enter takes ACCEPT / OFFER and Esc CANCEL, as in the bid panel): he opens at 50 % of his valuation and will go to 90-110 % of it. The player names a price in a dialog (`loc_BF6B4`, art `HAGBRUSH.PCC`); Micky accepts, raises his offer, makes a final offer, or loses patience (counter `loc_2D3F01`; where it starts was not found) and walks away for the rest of the mission.
- **Result** (`loc_BFB8C`): cash added, the item removed, and Micky's stock of that item raised. That stock makes him pay less for more of the same and sell that item cheaper later (2.2 steps 1 and 9).

### 2.5 Presentation

**Screen.** A 216x120 panel drawn at screen position (52,37) over the preparation screen; the screen under it is saved and restored (`loc_50EB0`, `loc_50F7C`). The panel picture already contains his face (top left), the text box (right, 140x81) and the four buttons. Button places inside the panel (from the button table `loc_1065E4`, entries 0x30-0x33): CANCEL (6,97), left arrow (63,97), amount field between the arrows, right arrow (134,97), OFFER (165,97). `MICKBOX.PCC` is the empty text box, used to clear it before each line. The name "Micky" is written under the face. No own background screen, no own music; no sound-effect call was found in his routines (L for "none at all": the button routines were not read).

**Face.** `loc_35D88(0x60)` selects speaker 96; the talking-head routines used for mercs and Gus animate eyes and mouth from portrait sheet `96` (same 148x69 layout as a merc portrait: face 56x50, eye frames, mouth frames).

**Palettes** (C, compared entry by entry): `MICK.PCC` and `MICKBOX.PCC` carry the same 256 colours as our game's `MAP.PCC`; sheet `96` carries the same 256 colours as our merc portraits (`MAIN.DAT` entry `0`).

**Text.** `EDT\MICKY.EDT`: 211 records of 200 bytes, each character stored one higher, spaces unchanged, zero-terminated (bytes after the terminator are leftovers). Loaded by the general quote loader `loc_31768` as text file 5 (table at `loc_109EA4`: AIM, DAY, POST, INV, GUS, MICKY) through `loc_BB134`; `loc_BAE18` replaces `$AMOUNT$`, `$AMOUNTBID$` or `$BUYAMOUNT$` with "$" and the number. A full decoded copy is easy to regenerate; the lines by use:

| Lines | Used for | Chosen by |
|---|---|---|
| 0-4 | first meeting | random |
| 5-28 | greeting on later visits: three blocks of 8 by number of meetings (under 3, under 8, more), inside a block two lines each for "never bought", "you got bargains", "fair deals", "you overpaid" (the most frequent outcome in the last 10 visits) | `loc_BCFD8` |
| 29-33 | greeting after a lost mission (50 %, from the third mission on) | `loc_BCFD8` |
| 34-51 | size of the lot: 3 sizes x 3 levels of premium items x 2 | `loc_BCFD8` |
| 52-66 | claimed condition, 3 lines per class from "mint" to "testin' material for any mechanic" | `loc_BCFD8` |
| 67-71 | "And all I be askin' for the lot be $AMOUNT$." | `loc_BCFD8` |
| 72-76 / 77-79 / 80-82 / 83-85 / 86-88 / 89-91 | reaction to no bid / insulting / below / exact / up to 125 % / above | `loc_BD20C` |
| 92-97 | sold (by how the bid compared) | `loc_BC440` |
| 98-99, 168-172 | bid refused | `loc_BC440` |
| 100-102, 121-125 | "$AMOUNTBID$ appears to be a popular bid" (rival) | `loc_BCAD8` |
| 126-130 | new minimum $AMOUNT$ | `loc_BCAD8` |
| 131-140 / 141-150 | player drops out / stays in | `loc_BCAD8` |
| 103-108, 152-156 | closing remarks after a sale (103-108 advertise that he buys) | `loc_BC440` |
| 109-120, 157-167, 173-210, 151 | selling to him: offers with $BUYAMOUNT$, refusals, patience, walking away | `loc_BFCA8` and helpers |

**Speech.** One recording per text line, raw 8-bit mono without header (`.8`, the same kind our game plays at 22050 Hz), in archives of the usual format (32-byte header, 80 places of 32 bytes: name, offset, size). Lines containing an amount are recorded in halves (`MIC67A.8` before the amount, `MIC100B.8` after), and the amount itself is spoken from number recordings in Micky's voice (`loc_39774` and the amount speaker; an "and" is inserted for amounts above 1000 that are not a multiple of 100).

### 2.6 Assets

| File | Entry | Size | Format | Use |
|---|---|---|---|---|
| `DAT\MAIN.DAT` | `96` | 9,109 | PCX 148x69, 8-bit, portrait palette | portrait sheet: face, eye and mouth frames |
| `DAT\MAIN.DAT` | `MICK.PCC` | 13,425 | PCX 216x120, 8-bit, map-screen palette | the panel with face, text box, CANCEL, arrows, OFFER |
| `DAT\MAIN.DAT` | `MICKBOX.PCC` | 4,697 | PCX 140x81, same palette | empty text box |
| `DAT\MAIN.DAT` | `HAGBRUSH.PCC` | 2,569 | PCX 100x30 | OFFER / CANCEL buttons (two states) of the selling dialog |
| `DAT\MAIN.DAT` | `MYBRUSH.PCC` | 1,090 | PCX 40x16 | small brush used by the selling dialog (our `MAIN.DAT` has an entry of the same name) |
| `EDT\MICKY.EDT` | - | 42,200 | 211 x 200 bytes, coded text | all his lines |
| `MIC\96M1` | 46 entries | 809,196 | `AND.VOC`, `DOLLARS.VOC` (Creative VOC), `5.8` ... `95.8` in fives, `100.8` ... `900.8`, `1000.8` ... `15000.8` | spoken amounts |
| `MIC\96M2` | 35 entries | 936,822 | `16000.8` ... `50000.8` | spoken amounts |
| CD `MIC\96A` | 79 entries | 13,457,760 | `MIC0.8` ... `MIC78.8` (67-71 as `MIC67A.8` etc.) | lines 0-78 |
| CD `MIC\96B` | 79 entries | 10,024,174 | `MIC79.8` ... `MIC151.8`, amount lines as `...A.8` / `...B.8` | lines 79-151 |
| CD `MIC\96C` | 60 entries | 5,360,768 | `MIC152.8` ... `MIC210.8` | lines 152-210 |
| `DG.EXE` | `loc_1099C9` (file 0x16CC6D) | 128 | 64 x (item, quantity rule) | shop table |
| `DG.EXE` | `loc_108F1A` (file 0x16C1BE) | 126 x 16 | price at +12 (16-bit), shop tier at +15 | item prices |

`96A`, `96B` and `96C` are only inside the CD image `jadg.gog` (plain ISO, 2048-byte sectors, folder `\MIC`); the installed `MIC` folder holds only the two number archives. About 29 MB, roughly 22 minutes of speech.

**Shop table** (DG item numbers; our item number in brackets; rule 0 = one, 1 = up to stack size, 2 = ammunition 5-25):

| Category | Rows |
|---|---|
| 0 (rows 0-18) | S&W .38 $100 [1], Colt .45 $150 [2], .38 ammo $10 r2 [54], .45 ammo $15 r2 [55], 9mm ammo $35 r2 [56], .357 ammo $20 r2 [57], 12g ammo $25 r2 [59], Knife $50 [15], 2 Pocket Vest $125 [50], 3 Pocket Vest $150 [51], Helmet $100 [35], First Aid Kit $100 r1 [73], Canteen $40 [65]; six rows without a price that are never picked (gas canister, jar, rag, oil can, money, rock) |
| 1 (rows 19-43) | Beretta $250 [3], .357 Magnum $300 [4], 12g Shotgun $200 [8], 12g Rifle $500 [9], Explosives $200 r1 [34], Plastic Explosives $300 r1 [33], .44 ammo $30 r2 [142], M14 ammo $40 r2 [60], M16 ammo $50 r2 [61], Mortar Shell $500 r1 [143], Combat Knife $100 [16], Tear Gas $100 r1 [22], Stun Grenade $150 r1 [24], Mustard Gas $250 r1 [26], Grenade $200 r1 [28], Detonator $100 r1 [64], Land Mine $250 r1 [17], Kevlar Helmet $250 [37], Kevlar Vest $500 [45], 4 Pocket Vest $175 [52], Medical Kit $200 r1 [74], Tool Kit $250 [75], Sun Goggles $100 [39], Gas Mask $200 [40]; Crowbar (no price) |
| 2 (rows 44-63) | .44 Redhawk $400 [136], Uzi $500 [138], M14 $900 [10], M16 $1000 [11], Mortar $3000 [141], Grenade Launcher $2500 [140], Machete $130 [164], Spectra Shield $1000 [47], Ultra Shield Vest $350 [49], 5 Pocket Vest $200 [53], Extended Ear $250 [43], Sniper Scope $150 r1 [66], Silencer $100 r1 [91], Metal Detector $300 [77], Locksmith Kit $250 [76], Camouflage Kit $250 r1 [71], Boobytrap Kit $250 r1 [145], Compound 17 $250 r1 [72], Chain Saw $300 [166]; Chunk of Steel (no price) |

Because rows without a price are re-rolled inside their category, the priced rows of category 0 are a little more likely each than their count suggests.

DG prices exist for 70 items; every one has a counterpart in our list (the modified guns, treated armour, radio, surveillance camera and so on are priced although Micky's table never offers them; they matter for selling). The full list with tiers is in the editor's Deadly Games items tab.

### 2.7 Code structure

| Routine | Line | Instr. | Job |
|---|---|---|---|
| `loc_BB474` | 275526 | 886 | make the offer (2.2); in multiplayer, send or wait for it |
| `loc_BB3D0` | 275441 | 57 | quantity for an item |
| `loc_BCF88`, `loc_BCF30`, `loc_376A8`, `loc_BB394` | 278234, 278192, 60167, 275408 | 34, 23, 22, 29 | class to condition, price class, rounding step, round to step |
| `loc_BD37C` | 278742 | 134 | open the panel, talk, take the first bid |
| `loc_BCFD8` | 278286 | 181 | the four opening lines |
| `loc_BAF14` | 275027 | 153 | draw the lot list into the panel |
| `loc_BC994` | 277651 | 100 | bid entry loop |
| `loc_BD20C` | 278538 | 84 | first reaction to the bid |
| `loc_BCE70`, `loc_BCE40` | 278110, 278089 | 58, 14 | per-frame tick: all bids in? timers run out? |
| `loc_BC044` | 276710 | 306 | decide: rival, winner, or another round |
| `loc_BCAD8` | 277790 | 231 | another round: announce, take the new bid |
| `loc_BC440` | 277108 | 383 | announce the result, deliver the items, history, refunds |
| `loc_BB134`, `loc_BAE18`, `loc_3983C`, `loc_397C8`, `loc_39774` | 275205, 274883, 63270, 63221, 63188 | 167, 112, 33, 16, 26 | Micky says a line: load, replace the amount, draw, speak |
| `loc_374DC`, `loc_371A8` | 60003, 59692 | 131, 79 | amount widget with arrows; draw an amount |
| Buying side total | | about 3,260 | of which roughly a fifth is multiplayer |
| `loc_BFCA8`, `loc_BFA38`, `loc_BFB8C`, `loc_BF4D0`, `loc_BF6B4`, `loc_BF9A4`, `loc_BFC54` | 282645 ... | 1,236 | selling to Micky |

Calls from outside: `loc_54764` (preparation screen: create at 105784, show at 105917, start-mission guard at 106285, sell at 106128 and 107647), `loc_2A72C` (tick, 39202), line 203616 (demand roll), `loc_4773C` (new game: clears `loc_32C130`, sets state `loc_2D3EC2` = -1).

**Globals.** Saved by `loc_C827C` / restored by `loc_C9228`: the offer `loc_32C10E` (34 bytes), Micky's stock `loc_32C130` (126 bytes), and the 0x800-byte game state block at `loc_2D38B8`, which contains everything else:

| Label | Meaning |
|---|---|
| `loc_2D3EC2` | bidding state: -1 idle, 0 collecting bids, 1 next round pending, 2 result pending |
| `loc_2D3E80` | timer for the pending step |
| `loc_2D3E84`, `loc_2D3E90`, `loc_2D3EF7`, `loc_2D3EF6` | leading bid, increment, number of tied leaders, round number |
| `loc_2D3EC1`, `loc_2D3EEC`, `loc_2D3EEB` | winner (4 = the rival, -1 = nobody), deal class, class of the player's bid |
| `loc_2D3E68`, `loc_2D3E70` | cash; money held for the current bid |
| `loc_2D3EF4`, `loc_2D3D2A[10]` | number of meetings; outcome history |
| `loc_2D3EF5` | last mission was lost |
| `loc_2D3F0A`, `loc_2D3D34[126]`, `loc_2D3F01`, `loc_2D3EAA` | he buys this mission; demand % per item; patience; walked-away line |
| `loc_2D3E98`, `loc_2D3E9A`, `loc_2D3E9C`, `loc_2D3EF9`, `loc_32C00C` | missions played; campaign mission number; campaign length; scripted campaign; game mode (3 and up = campaign) |
| `loc_30E240` + 0x60 x player | per player: bid (+0), still bidding (+0x16), active (+0x17) |

**Library routines and their counterparts in our game.** Matched by comparing instruction sequences of both listings (1.00 = identical shape); "read" = also confirmed by reading.

| DG | JA1 | Match | Job |
|---|---|---|---|
| `loc_5B004` | `loc_53538` | 0.84 | random(n) (already used by our AI patch) |
| `loc_5AD60` | `loc_532BC` | 1.00 | load a picture entry from an archive |
| `loc_5A584`, `loc_5A558` | `loc_52AE0`, `loc_52AB4` | 1.00 | copy a rectangle; fill a rectangle |
| `loc_44CA8`, `loc_44A74` | `loc_3625C`, `loc_36090` | 1.00 | draw text; draw a number |
| `loc_2E950` | `loc_23468` | 0.98 | draw an item picture |
| `loc_50EB0`, `loc_50F7C` | `loc_467E4`, `loc_468B0` | 1.00 | save / restore the screen under a popup |
| `loc_376F0` | `loc_29428` | 1.00 | popup box animation |
| `loc_9178C`, `loc_90CCC` | `loc_67BF0`, `loc_673AC` | 1.00, 0.57 | hide / show the mouse pointer |
| `loc_91210` | `loc_678E8` | 0.71 | per-frame input poll |
| `loc_5E3D0`, `loc_5E350` | `loc_5616C`, `loc_560F4` | 1.00, 0.90 | key waiting; read key |
| `loc_34130` | `loc_27D24` | 0.86 | message box |
| `loc_31768` | `loc_24F08` | 0.58, read | quote loader: text record plus speech entry, `A.8` / `B.8` halves |
| `loc_31B48` | `loc_252B0` | 0.82 | replace a `$KEY$` in a line |
| `loc_36214` | `loc_28C84` | 0.69 | talking-head dialog |
| `loc_39774` | `loc_4C26C` | 0.62 | prepare a spoken amount ("and") |
| `loc_59764` | `loc_51D50` | 0.56, read | add an item record to the pool / base stock |
| `loc_5B200` | `loc_53708` | 0.62 | fill in a new item record |
| `loc_CF5D0`, `loc_CF597` | `loc_756A0`, `loc_75668` | 1.00 | memset, sprintf |
| `loc_91830`, `loc_91E58`, `loc_31D80` | none | - | DG's button objects (create, test, remove); our game tests click regions with `loc_67CD8` / `loc_682AC` |
| `loc_374DC`, `loc_371A8`, `loc_44520`, `loc_35D88`, `loc_34530` | no close match | below 0.6 | amount widget, amount drawing, wrapped text, select speaker, speak with face; our game has routines for these jobs (fee dialog `loc_46328`, speech `loc_25D20`) but of different shape |

## 3. What our game already has

| Need | In JA1 | Conf. |
|---|---|---|
| Day flow | `loc_4FB94`: after the office, lines 97456-97474: save `OFFICE.SAV`, `inc dword [loc_229FA4]` (day number), `call loc_2A268`, `call loc_432F4` (map screen, first entry of the day), then save `DAY.SAV`. | C |
| Map screen | `loc_432F4` (lines 78473-79543). Entry: `loc_43F54` draws it, then the loop at `loc_43352` runs `loc_678E8` every frame. Two ways out, both guarded by "Costs are higher than you can afford!": key (`loc_43391`, line 78540) and click (`loc_438BA`, line 78978). Timers `loc_47020` / `loc_47040` are already used there. `MAP.PCC` is 320x146; the finance panel (`FINANCE.PCC`, `MAPPAN.PCC`) is below. | C |
| Money | Cash `loc_229FC4` (signed 32-bit); the day's projected result `loc_229FCC`; projected balance `loc_229FC8` = cash + result, recomputed by `loc_51178`. | C (meaning from the code that adds, subtracts and compares them) |
| Where bought items go | The base stock: count per item `_guest_stock` (256 bytes since `patch-items.ps1`; originally `loc_93DD4`, 136) plus a linked list of 7-byte nodes (item, units, condition, next; head `loc_229C78`). `loc_51D50(record, 0)` adds a 12-byte item record (at most 99 per item); `loc_51CB0(item, units, condition)` makes one node. This is the counterpart of DG's inventory pool. | C |
| Item prices | **None.** The item record has 12 bytes and no price; nothing in the game buys or sells items. `game\data\items.json` has no price field either. | C |
| Items | All 70 priced DG items exist: the originals under their JA1 numbers, the rest as added items 136-166 (table in 2.6). JA1-only items (smoke bomb, Molotov, beer, gas detector, locator strobe, wall probe, camera, antidote, the Eagle grenades, ...) have no DG price. | C |
| Text and speech | The same quote loader (`loc_24F08`) with 11 text files (`AIMQUOTE`, `DAYQUOTE`, `PSTQUOTE`, `JACQUOTE`, `INVQUOTE`, `SIGQUOTE`, `QSTQUOTE`, `BREQUOTE`, `NATQUOTE`, `SANQUOTE`, `INTQUOTE`; name table `loc_24BA0`, folder table `loc_24C2F`), `A.8` / `B.8` halves, `dollars.voc` / `and.voc` and the `INV\MONEY` number archive. Jack, Brenda and Santino are talking heads with portraits 64-66 in `MAIN.DAT`. | C |
| Speech port path | `host-mods-speech.c` already packs WAV files from `game\data\speech\` into archives of at most 79 entries at start. | C |
| Portrait store | `MAIN.DAT` with 256 places (roster patch), entries named by number. Number 96 is inside the range of added mercs (67-98), so Micky needs another entry name. | C |
| Saves | `loc_4EBC8(name)` writes slot saves, only between days; the map screen sits between `OFFICE.SAV` and `DAY.SAV`. The stock block in the save is still 136 counts and nodes of items 136+ are skipped (`items_stock_save_skip`, line 100158): **stock of added items is lost on save and load** (already item 8 of the open list in `editor-and-mods-status.md`). | C |
| Progress measure | Day number `loc_229FA4`. A count of sectors held was not looked up. | C / U |

## 4. Concept for our game

### 4.1 Trigger

| | Deadly Games | Our game | Kind |
|---|---|---|---|
| Unit | one mission | one day; the roll is made when the map screen opens for a new day (`loc_432F4` with its first argument set, after `loc_43F54` has drawn it) | adaptation (a DG mission and a JA1 day are the same step of the campaign) |
| Chance | 0 % before the first mission, then 85 % | 0 % on day 1, then 85 % per day; `chancePercent` in `micky.json` | DG-faithful by default |
| At most | once per mission | once per day | DG-faithful |
| Moment | at once when the screen opens | after a short random wait on the map screen (default 2-8 s, `delaySeconds` in the data; 0 = at once), so that he "drops by" while the player plans | adaptation (the user's wish) |
| Leaving | mission cannot start while a bid is undecided | the day cannot start while a bid is undecided: a third guard next to "Costs are higher than you can afford!" at `loc_43391` and `loc_438BA`, with DG's sentence reworded to "...start the day..." | DG-faithful |
| Buying service | 85 % when he is there, never before the first meeting | same, once selling exists (phase 2) | DG-faithful |

85 % means he is there almost every day. The user described him as showing up "occasionally"; if that is the wish, the number in the data is the only thing to change (see open questions).

### 4.2 The shop screen: transplant DG's routines and art (recommended)

Recommendation: **transplant**, as with the earlier ports. Reasons: the art fits our map screen without conversion (same palettes, 216x120 fits over the 320x146 map), the routines call library code that exists in our game in identical or near-identical shape, his behaviour is the code (lot building, three prices, rival, greeting history), and the project rule asks for the original, not an approximation. A host-drawn screen would need its own text, face animation and speech timing and would still have to re-implement all of 2.2-2.3.

What changes in the transplant:

- Multiplayer parts are cut: player loops become "the player", network sends (`loc_A0B12`) and the wait for the leader go.
- DG's button objects (`loc_91830`, `loc_91E58`, `loc_31D80`) are replaced by click-region tests of our game (`loc_67CD8`) on the four button places; the amount widget (`loc_374DC`) is rewritten small (two arrows, a step, a number).
- "Micky says" goes through our quote loader `loc_24F08` with a twelfth text file. Its name and folder tables are copied to the stack with fixed sizes, so they move to host arrays the way other tables did.
- Inventory record: DG's 13-byte record becomes our 12-byte one; delivery calls `loc_51D50`.
- Cash is `loc_229FC4`; after any change `loc_51178` and a redraw of the finance panel.
- The tick (`loc_BCE70`) is called from the map loop at `loc_43352`.
- The panel sits at (52,13) instead of (52,37) so it stays inside the map picture (adaptation; DG's position overlaps our finance panel by 11 rows).

### 4.3 Stock and prices as data

`game\data\micky.json`, loaded by the host at start into arrays the transplanted code reads (the pattern of `_guest_items`), with an editor tab later. Defaults are DG's numbers. Sketch:

```json
{
  "enabled": true,
  "chancePercent": 85, "firstDay": 2, "delaySeconds": [2, 8],
  "buysChancePercent": 85,
  "lotSizes": [[95, 2], [50, 3], [25, 4], [0, 5]],
  "conditionClasses": [[90, 5], [50, 4], [20, 3], [5, 2], [0, 1]],
  "conditionRanges": [[1, 30], [31, 60], [61, 80], [81, 95], [96, 100]],
  "ammoAddOnPercent": 75,
  "priceCeilings": { "by": "day", "steps": [[3, 100], [6, 150], [9, 200], [12, 250], [15, 300], [20, 400], [25, 500], [32, 1000], [40, 2000]] },
  "stock": [
    { "item": 1, "category": 0, "quantity": "one" },
    { "item": 54, "category": 0, "quantity": "ammo" },
    { "item": 73, "category": 0, "quantity": "stack" }
  ],
  "prices": [ { "item": 1, "price": 100, "tier": 1 }, { "item": 136, "price": 400, "tier": 3 } ]
}
```

- `stock`: DG's 56 priced rows translated to our item numbers (2.6), three categories. Editable: add JA1-only items here.
- `prices`: price and tier per item. Defaults: DG's 70 prices. JA1-only items get no price until one is entered, so Micky neither offers nor buys them (an item without a price is "not sold", as in DG). Prices could instead be a `price` / `shopTier` field in `items.json`; one place is enough, and `items.json` is the more natural home for an editor (open question).
- `priceCeilings`: DG ties the ceiling to campaign progress in missions, which our island campaign does not have. Adaptation: by day number with the steps above (DG's ten steps stretched over about 40 days), or by sectors held if that count is wanted (not located yet). This table is the main balance lever: without it he can offer an M16 on day 2.
- Everything else (firmness odds, rival formula, rounding) stays in code as in DG unless asked for.

### 4.4 Assets to port

All of 2.6, the originals, no stand-ins:

| Asset | Into | Note |
|---|---|---|
| `MICK.PCC`, `MICKBOX.PCC` | generated `MAIN.DAT` (as the portraits of added mercs are) | unchanged; palettes equal |
| portrait sheet `96` | `MAIN.DAT` under a free name (99 or `MICKY`), plus the host's speaker tables | unchanged; face animation needs the speaker selection to accept it (the roster patch did this for mercs 67-98) |
| `MICKY.EDT` | `EDT\MICQUOTE.EDT` generated from an editable text file under `game\data\micky\` | record size 200; "mission" wording adjusted to "day" only in our own message-box sentence, not in his lines |
| speech lines 0-210 | `game\data\speech\micky\*.wav`, packed at start into three archives of at most 79 entries | from the CD image; an extraction step like `editor\tools\extract-dg-speech.mjs` |
| spoken amounts (`96M1`, `96M2`) | two more archives | needed, or he falls silent at every price |
| `HAGBRUSH.PCC` | with phase 2 (selling) | |

### 4.5 Save games

- Micky's state is small: meetings, 10 outcomes, his stock per item (256 bytes), demand per item (256), a few flags; under 600 bytes. The offer itself never needs saving because saves happen only between days and the visit is settled before the day starts.
- Recommended: a companion file next to each save (`gameN.sav` -> `gameN.micky`, same for `OFFICE.SAV`, `DAY.SAV`), written and read at the points where `loc_4EBC8` and the loader run. An old save without it means "never met Micky". This leaves the save format alone. Alternative: append a block to the save file; needs proof that the loader ignores trailing bytes (U).
- **Bought items in the base stock must survive a save.** Today stock of items 136 and up is dropped. Micky sells the Redhawk, Uzi, launcher, mortar and shells, so this gap has to be closed first (same companion file, or the extended stock block).

### 4.6 Implementation plan

| # | Step | Size | Depends on |
|---|---|---|---|
| 1 | Save stock of added items (companion file or extended block); test with the combat save | about 40 instructions at `loc_51508` / `loc_51590`, or host code | - |
| 2 | Data: `micky.json` (prices, stock, odds), host loader `host-mods-micky.c`, arrays for the patch; extraction tool for art, text and speech; generated `MAIN.DAT` entries, `MICQUOTE.EDT`, speech archives | host C about 400 lines, tool about 200 | - |
| 3 | Twelfth quote file and Micky as speaker (tables of `loc_24F08`, face selection, amount speech from his archives) | 3-5 sites, about 80 instructions | 2 |
| 4 | Offer generation: `loc_BB474`, `loc_BB3D0`, `loc_BCF88`, `loc_BCF30`, `loc_376A8`, `loc_BB394` without network parts, reading the host arrays | 6 routines, about 800 instructions | 2 |
| 5 | Panel and talk: `loc_BD37C`, `loc_BCFD8`, `loc_BAF14`, `loc_BB134`, `loc_BAE18`, `loc_BD20C`, bid entry (`loc_BC994` rewritten on click regions) | 7 routines, about 900 instructions | 3, 4 |
| 6 | Decision and delivery: `loc_BCE70`, `loc_BC044`, `loc_BCAD8`, `loc_BC440` single-player, delivery through `loc_51D50`, cash through `loc_229FC4` | 4 routines, about 750 instructions | 5 |
| 7 | Hooks in `loc_432F4`: roll and delay at entry, tick in the loop, guard at both exits; companion save of his state | 4 sites, about 60 instructions | 6 |
| 8 | Test: harness script that enters the map screen with the chance forced to 100 %, bids, checks stock and cash, saves and reloads | script | 7 |
| 9 | Editor tab "Micky" (prices, stock rows, odds, his lines) | editor work | 2 |
| 10 | Phase 2, selling to Micky: `loc_BFCA8` and helpers, `HAGBRUSH.PCC`, a "sell" spot on the screen where the base stock is handled | 7 routines, about 1,240 instructions, plus UI hook | 6 |

Steps 1-8 are the buying side: about 2,600 transplanted instructions in 17 routines plus about 180 new ones, comparable to the enemy-AI second step and the item patch together.

### 4.7 Risks

- **Offsets in transplanted code**: every global and struct offset must be re-pointed; DG's player and soldier structures differ. The merc comment after a deal (`loc_BC440`, lines 277426-277490) walks DG soldier fields and is best dropped or redone.
- **Talking head on the map screen**: our map screen never shows a speaking face. Whether the face routines (`loc_28C84` family) work over it without side effects is untested; the first thing to try in step 3.
- **Quote loader tables**: `loc_24F08` copies its tables into fixed stack space; a twelfth entry changes the frame. The roster patch already touches this routine (`roster_quote_done`), so the edit must be made on top of it.
- **Speech volume**: 211 lines, about 29 MB, in archives the game reads fully or by entry; memory use of the archive directory is small but untested for three extra archives.
- **Balance**: our game has far less cash flow early on than a DG campaign, and nothing else to spend money on but wages. An 85 % daily dealer with DG prices may be too generous or irrelevant depending on the day; the ceilings table and the chance are the levers.
- **Equipment progression**: JA1 hands out better guns by sector. A mortar or M16 early changes that; the ceilings by day guard it.
- **Launcher, mortar, shell** are still inert in our game (status list item 3). Until their behaviour is ported, the default stock should leave them out, or he sells things that do nothing.
- **Timer unit** of the 10-20 s wait is read as milliseconds (L); to be confirmed when the tick is hooked.
- **The other session** working on `host.c` and the build scripts: all of this is additive (one new host file, one new patch script), but `build-host.cmd` and `build-and-probe.ps1` each need one line.

### 4.8 Open questions for the user

1. **How often?** DG's rule is 85 % before every mission after the first. Faithful default (he is there most days), or truly occasional (for example 25-30 % per day)? It is one number in the data either way.
2. **Lot and bid, as in DG, or a price list?** DG's Micky sells one mixed lot for one bid, with a rival and no choice of items. A shop where single items are picked would be a new design, not a port. The concept assumes the DG way.
3. **Selling to Micky**: include as phase 2 (about 1,240 more instructions and a place on the screen to hand him an item from the base stock), or leave out?
4. **Progress measure for the price ceilings**: day number (simple, proposed steps in 4.3) or sectors held?
5. **Prices of JA1-only items** (smoke bomb, Molotov, beer, gas detector, locator strobe, wall probe, camera, antidote, Eagle grenades, mine markers): leave them unsold, or set prices so he can offer and buy them? And should prices live in `items.json` (one more field per item) or in `micky.json`?
6. **Launcher, mortar and shells**: keep them out of his stock until their behaviour is ported?
7. **Waiting for his answer**: keep DG's 10-20 s "I be in touch" (and the rival's rounds), or shorten it?
8. **Where he appears**: only on the map screen at the start of the day, as proposed, or also later (for example after returning from a sector)?
9. **Save handling**: companion file per save (proposed) or a changed save format?

## 5. Extracted assets

The game now reads Micky's subtitles from `game/data/voices/micky/stringtable.xml`. Use `STR_JAP_VOICE_MICKY_<number>` for each cue and keep `$AMOUNT$`, `$AMOUNTBID$`, and `$BUYAMOUNT$` in translations where they appear. The speech and amount recordings retain their existing files.

Done 2026-11-28 with `editor\tools\extract-dg-micky.mjs` (Node, standard library only; `--dg`, `--data`, `--install`, `--list`; reads the disc image `jadg.gog` directly as ISO 9660). It writes `game\data\micky\`: 318 files, 30,730,625 bytes (29.3 MB). Running it again rewrites only files that changed. Nothing in the game reads these files yet.

| What | Files | Bytes | Notes |
|---|---|---|---|
| Pictures | 17 PNG | 26,095 | list below |
| `graphics.json` | 1 | 20,173 | per PNG: source entry and rectangle, size, palette name, see-through colour, whether this game has the same picture; the three palettes as 256 RGB values each |
| `lines.json` | 1 | 40,484 | 211 entries `{ id, text, use }`, one per line of the file; text exactly as stored (his lines carry their own quotation marks and a closing space; longest 193 characters) |
| `speech\*.wav` | 218 | 28,844,614 | lines 0-210 from the disc archives `\MIC\96A`, `96B`, `96C` (79 + 79 + 60 entries); 28,835,022 samples, 21 min 48 s |
| `amounts\*.wav` | 80 | 1,744,352 | `5` ... `95` in fives, `100` ... `900`, `1000` ... `50000` in thousands, `and`, `dollars`, from `MIC\96M1` (45 entries) and `96M2` (35) |
| `sounds.json` | 1 | 54,907 | per WAV: source archive and entry, rate, samples |

**Pictures.** All are indexed PNG (colour type 3, 8 bit): a pixel value is the game's colour number and the PNG palette is the 256 colours stored in the source picture, so a loader needs no colour matching. `panel.png` uses colour numbers that share an RGB value, so it must stay indexed (or be mapped back with care); the others would survive a true-colour round trip (`usedColoursAllDifferent` in `graphics.json`).

| PNG | Source (`DAT\MAIN.DAT`) | Size | Colour 0 |
|---|---|---|---|
| `portrait.png` | `96` | 148x69 | solid (the black unused corners of the sheet); the sheet is copied whole |
| `panel.png` | `MICK.PCC` | 216x120 | not used |
| `box.png` | `MICKBOX.PCC` | 140x81 | not used |
| `haggle.png` | `HAGBRUSH.PCC` | 100x30 | not used |
| `button-offer.png`, `-pressed` | `PANELS.PCX` (88,256) and (88,271) | 44x15 | not used |
| `button-cancel.png`, `-pressed` | `PANELS.PCX` (132,256) and (132,271) | 44x15 | not used |
| `button-accept.png`, `-pressed` | `PANELS.PCX` (88,209) and (217,206) | 50x15 | not used |
| `arrow-button.png`, `-pressed` | `PANELS.PCX` (240,49) and (220,49) | 20x16 | not used |
| `arrow-left.png`, `arrow-right.png` | `PANELS.PCX` (192,67) and (206,67) | 14x10, 12x10 | **see-through** |
| `amount-field.png`, `amount-field-end.png` | `PANELS.PCX` (230,77) and (240,77) | 38x16, 28x16 | not used |
| `disabled-dither.png` | `PANELS.PCX` (242,2) | 18x16 | **see-through** |

Where the button pictures come from (C, read in the listing): the button sheet is `PANELS.PCX` (320x300; our `PANELS.PCC` is 320x160 and has no OFFER, CANCEL or ACCEPT). The button table `loc_1065E4` has 12-byte entries that start 4 bytes in: x, y, piece, pressed piece, kind, arrow piece, arrow offset x, y. The piece table starts at `loc_1072B2`: x, y, width-1, height-1 on the sheet. Bid panel buttons 0x30-0x33: CANCEL pieces 114/115, OFFER 112/113, both arrows pieces 45/44 with arrow pieces 25 (left, offset 4,2) and 26 (right, offset 3,2); the routine draws the arrow one row lower than the offset says. Selling dialog (`loc_BF6B4`): arrows are buttons 0x12 and 0x13 at (100,34) and (167,34), amount field pieces 19 and 123 at (122,34) and (137,34), CANCEL button 0xB2 at (90,55), OFFER 0xB4 or ACCEPT 0xB3 at (156,55); `HAGBRUSH.PCC` is loaded into the sheet at (0,160) and `MYBRUSH.PCC` at (220,49), over the two arrow buttons. Sheet pieces are drawn by `loc_59D00`, which skips colour 0; only the two arrows and the dither pattern contain colour 0, so only those PNGs mark it see-through. `loc_31D80`, called for the four panel buttons when the panel opens, lays the 18-column pattern at sheet (242,2) over a button through a colour table that turns colour 27 into colour 112 (a greyed-out button, L).

**Palettes** (compared entry by entry by the tool, result in `graphics.json`):

- `MICK.PCC` and `MICKBOX.PCC` against our `MAP.PCC`: all 256 colours equal. Confirmed.
- Sheet `96` against our merc portrait `0`: all 256 colours equal; 59 of our portrait entries 0-66 carry exactly this palette. Confirmed.
- `PANELS.PCX` and `HAGBRUSH.PCC` carry one palette of their own: 248 entries differ from the map palette and 240 from our `PANELS.PCC`. It is a slightly different copy of the same colours (for the 36 colours the button pictures use, at most 9 of 255 per channel off). Deadly Games shows the sheet with the palette of the screen (its preparation screen `INV-ASS.PCC` has the map palette), colour number for colour number. So the button PNGs must be drawn by colour number on our map screen, not by their stored RGB.

**Speech.** Every one of the 211 lines has text and a recording; no exceptions. 176 lines are one file; 35 lines with an amount are recorded in parts: `<n>A` before the amount, `<n>B` after it (67-71, 109-114, 122, 123, 125, 127-129, 183-187, 201 have only A; 101, 200, 202-204 only B, the amount comes first; 100, 102, 121, 124, 126, 130, 205 have both). `.8` entries are copied sample for sample (30,557,448 samples = the sum of the entry sizes) as WAV, 8-bit unsigned mono, 22050 Hz. `AND.VOC` and `DOLLARS.VOC` are Creative Voice files, version 1.10, one sound block each, unpacked 8-bit; their rate byte 211 means 22222 Hz, which is what the WAV header says (6,490 and 11,916 samples).

**Checked.** All 17 PNGs decoded again and compared with the source pictures: every pixel's colour number and RGB value equal. `lines.json` encoded back equals the text of all 211 records. All 298 WAV headers are consistent, the sample data equals the source entry, and the 298 files match the 298 archive entries.

**Not copied because our game has them unchanged**: `MYBRUSH.PCC`, `PANEL_B.PCC` and `PANEL_P.PCC` (the selling dialog's background is the ordinary message panel) are identical in both games' `MAIN.DAT`. `amount-field*.png` and `disabled-dither.png` also exist in our `PANELS.PCC` at the same place with the same colour numbers; they were written anyway to keep the set complete.

**Missing or uncertain.**

- No small face (28x29) exists for Micky: `FACES.PCX` in Deadly Games has 77 cells (speakers 0-76) and he is speaker 96.
- Sound: 2.5 said no sound call was found. The button routines do play one: `loc_680E0` (called from `loc_91E58` and the amount widget) plays sound number 0 at 11025 Hz through `loc_68474`. Which file sound 0 comes from was not traced (L: the first entry of `FX\MAINSND`). `FX\MAINSND` is byte for byte the same file in both games, so nothing was copied. No other sound was found in his routines.
- The panel picture's own CANCEL, OFFER and arrow buttons differ in some pixels from the sheet pieces; which of the two the player sees at which moment (panel as loaded, greyed out, redrawn from the sheet by `loc_91830`) was not followed to the end.
- The line uses in `lines.json` follow the table in 2.5. Inside the selling block (109-120, 151, 157-167, 173-210) the finer labels are read from the wording and marked "(by wording)"; only 151 (said when the same item is offered again) and 205 (jammed gun) come from the code. The order of the three "premium levels" inside each lot size (34-51) is taken from the file order, not checked in `loc_BCFD8`.
