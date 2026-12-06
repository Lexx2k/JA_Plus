# True-colour drawing: sizing study and staged plan

Written 2026-11-28. Read-only study of `temp\sr-probe\windows-host\seg01.inc` (game code), `seg02.inc` (game data) and `host.c`. Nothing in the project was changed. Labels such as `loc_52AE0` are listing addresses (JA.EXE file offset − 0x470A4). "Calls" are counts of `call` lines in the listing as it stands today (with the staged patches applied).

Backlog item 7 in `editor-and-mods-status.md` asks for more colours than the 256-colour palette, by changing the game's own drawing routines.

## Summary

- The game never touches pixels from its game logic. Every pixel is written by a small hand-written library (about 30 routines around `loc_522A0`–`loc_53204`, the FLIC decoder at `loc_5B0FC`–`loc_5B6E4`, and the tile programs), plus about 27 inlined page copies. A scan for byte accesses through a frame or buffer pointer outside these routines found none.
- All buffers are reached through pointer variables or passed as arguments, with the stride passed as an argument. But every call site computes byte offsets itself (`buffer + y*320 + x`): about 600 sites for the screen, 250 for the off-screen page, 120 for the tactical canvas.
- The game leans on colour indices everywhere: 34 remap tables (merc colours, darkening, greyscale), font colours passed as indices, colour keys 0, 23, 24 and 28, palette fades at 55 call sites, palette cycling on five screens, and two effects that do arithmetic on index values.
- Recommended route: keep the 8-bit frame exactly as it is and let the same blit routines maintain a second, true-colour plane beside every pixel buffer (a "twin"). The host shows the twin where it is valid and the palette colour elsewhere. This gives full colour picture by picture, keeps every index trick working, and leaves the 8-bit frame bit-identical for the existing replay tests.
- A straight conversion of the frame to 32 bits is possible but has no partial stage: nothing works until every routine, every remap and every palette effect is redone.

## 1. Frame buffers

### What the game draws into

| Buffer | Reached through | Size | Use |
|---|---|---|---|
| VGA frame, `0xA0000` | `loc_95678` (initialised to `0x000A0000` in `seg02.inc`; 603 references) | 320×200 | The visible frame. Also set directly at `loc_5BFF8` (FLIC player, `mov ebp, 0xa0000`) and `loc_68594` (mouse set-up, `loc_337CFC`). |
| Off-screen page `loc_25CDB8` | `loc_93E60` (249 references), also `loc_93E80` | 64,000 bytes, 320×200 | Screens are composed here and copied to the frame. |
| Canvas `loc_22A4EF` | used by address (122 references) | 96,769 bytes | Tactical map canvas, 384 wide (stride `0x180`) × 252, view origin `loc_22CF0F` (28 rows and 32 columns of margin). On other screens the same memory is a store for saved screen rectangles, stride `0x17C` (`loc_467E4`, `loc_468B0`), and effect work space (`loc_22ACEF`). |
| Sprite sheet `loc_EDE08` | `loc_93454` | 51,200 bytes, 320×160 | Interface sprites of the current screen (buttons, icons, cursor shapes), filled by the PCX decoder (`loc_46EC4`). |
| `loc_241EF0` | `loc_93E5C` (31 references) | 110,280 bytes (table at `loc_93E8C` says 640×150) | Map and office screen work page. |
| `loc_110B84` | `loc_93E6C` (115 references) | 22,572 bytes | Inventory and merc panel work buffer. |
| `loc_10E3A0` | `loc_93E70` | 10,212 bytes, stride `0x94` | Large portrait (`loc_28898` decodes the portrait PCX here). |
| `loc_9CDE0` | `loc_93E68` | 17,280 bytes, stride `0xD8` | Body picture (`b.pcc`/`p.pcc`, `loc_46B1C`). |
| `loc_A1160`, `loc_9CB40` | `loc_93E74`, `loc_93E7C` | 672 bytes each, 42×16 | Cursor picture and the pixels saved under the cursor. |
| `loc_A1400` | `loc_93E78` | 224 bytes | Small work buffer. |
| `loc_26C7B8` | `loc_93E64` | 100,000 bytes | File read buffer for packed PCX data (not pixels). |

All of these are static memory in the game's data segment. None is allocated at run time, so the pointer variables never change. Only the canvas `loc_22A4EF` is addressed by its label.

### How a frame reaches the window

- The host maps `0xA0000`–`0xBFFFF` (`host.c`, `VirtualAlloc((void *)0xa0000, 0x20000, ...)`) and treats the first 64,000 bytes as the frame (`video`).
- Palette: the host records writes to ports `0x3C8`/`0x3C9` into `vga_bitmap.colors` (`X86_OutPortProcedureImpl`).
- Presentation: at most 60 times a second the host calls `StretchDIBits` with the 8-bit frame and that palette (`WM_PAINT` handler), or `HostMenuPaint` on the main menu. It runs from the port and timer path, not at a point the game chooses, so it can show a half-drawn frame exactly as the original hardware did.
- Page copies: the game copies the off-screen page to the frame with inlined `repne movsd` sequences (list in section 2) and with `loc_52AE0`.

## 2. Drawing routines

Convention in the tables: "1 bpp beyond stride" says what, apart from the element size, ties the routine to one byte per pixel.

### Core blits and fills (hand-written, stack or register arguments)

| Label | What it does | Calls | 1 bpp beyond stride |
|---|---|---|---|
| `loc_52AE0` | Opaque rectangle copy. `eax` dest, `edx` source, `ebx` width, `ecx` height, stack: dest stride, source stride. Rows by `repne movsd` + `movsb`. | 160 | None. 19 calls read from the frame (saving what is under something). |
| `loc_522A0` | Copy with one see-through colour (`[ebp+0x20]`, in practice 0). | 19 | Colour key is an index. |
| `loc_522E4` | Copy through a 256-byte remap table, then skip the key colour. | 24 | Table lookup per pixel (`mov bl,[esi]` / `mov bl,[ebx]`: the table must sit on a 256-byte boundary). Callers change single table entries before the call (see section 3). |
| `loc_5232D` | Same, key tested before the remap. Used by the text drawer. | 1 | Table lookup. |
| `loc_523CE` | Half-size copy (every second pixel and row) through a table. | 1 | Table lookup. |
| `loc_52425` | Sprite blit: remap table, see-through key, and a second key that darkens the destination pixel through a second table (`mov dl,[edi]` / `mov dl,[edx]` / `mov [edi],dl`). | 3 | Table lookups; **reads the destination pixel**. |
| `loc_52481` | Remap a rectangle in place through a table (darken, grey out). | 12 | **Reads and rewrites the destination**. |
| `loc_52AB4` | Fill a rectangle with one colour, row by row through `loc_756A0` (memset). | 14 | Colour is an index. |
| `loc_756A0` | memset. About 15 of its 78 calls clear a pixel buffer (for example `mov ebx, 0xfa00` / `mov eax, [loc_95678]`). | 78 | Colour is an index. |
| `loc_52B7C` + `loc_524B9` | Scaled copy, nearest neighbour, fixed point. | 7 | None. |
| `loc_52C10`, `loc_52C98` | Dissolve: copy pixels in the order of a shuffled table (`loc_28EE30`). | 1, 4 | None. |
| `loc_52DC8` | Compute `buffer + x + y*stride` and `call esi`: runs a tile program (below). | 37 | The tile programs are machine code that stores bytes. |
| `loc_52F9C` (through `loc_532BC`) | PCX decoder: finds the entry by name in an archive directory (`loc_534A4`), unpacks straight into a destination with a given stride. `eax` file, `edx` directory, `ebx` name, `ecx` dest, stack: stride. | 68 | Writes index bytes. The PCX's own palette is not used here. |

### Inlined page copies (in game code, not library calls)

Pattern: `mov ecx, <bytes>` / `mov esi, [...]` / `mov edi, [...]` / `repne movsd` / `repne movsb`.

| Function | Copy | Bytes |
|---|---|---|
| `loc_46BF4` (22 calls), `loc_4891C`, `loc_555DC` | off-screen → frame | `0xFA00` (whole page) |
| `loc_46C1C` (6 calls) | off-screen → frame | `0xB680` |
| `loc_10398`, `loc_10454`, `loc_176C8` (2), `loc_23B4C` (2), `loc_2F928` (2), `loc_55FD8` | off-screen → frame | `0x1180`, `0x1680`, `0x2300` (top panel rows) |
| `loc_2A268` | off-screen → frame | `0x80C0` |
| `loc_42148` | frame → off-screen, and back | `0xB2C0` |
| `loc_44380`, `loc_47AE4` | frame → `loc_22A4EF` | `0xB2C0` |
| `loc_652B8` | frame → off-screen | `0xB2C0` |
| `loc_1259C` (2) | canvas rows → frame | row width |
| `loc_5D2D4`, `loc_5E2EC`, `loc_5E7DC`, `loc_5E960` (2) | between the pages at `loc_93E80`/`loc_93E88` and the frame | `0xFA00` |
| `loc_66B18`, `loc_66BE4` (2) | `loc_22ACEF` → frame, and a one-row scroll inside `loc_22ACEF` | `0xFA00`, `0xF8C0` |

About 27 sites in 20 functions.

### Sheet, panel and line helpers (compiled game code calling the core)

| Label | What it does | Calls |
|---|---|---|
| `loc_467E4`, `loc_46850` | Save a screen rectangle (table `loc_936BA`) into the store at `loc_22A4EF`. **Reads the frame.** | 40, 1 |
| `loc_468B0` | Put a saved rectangle back on the frame. | 23 |
| `loc_46920`, `loc_46990`, `loc_469F0` | Draw sprite number n of the sheet `loc_93454` (rectangle table `loc_93732`) to the frame or a given buffer, see-through 0 (`loc_522A0`). | 28, 4, 42 |
| `loc_46A4C` | Sheet sprite through table 0 with entry `0x1B` forced to 0. | 10 |
| `loc_46750` | Item picture (`PICPTR`, widths 42/30/16 × 16 rows) through table 0 with entry `0x17` (23) set to a colour the caller gives: the picture's shadow colour takes the background's colour. | 8 |
| `loc_46C44` | Frames and lines: copies one-pixel strips of the sheet through table 0 with entry 1 set to the wanted colour (8 calls to `loc_522E4`). | 17 |
| `loc_46B98` | Copy body picture into the inventory buffer. | 4 |
| `loc_41788` | Bars (health and so on), made of sheet sprites. | 4 |
| `loc_3DB3C`, `loc_254F0`, `loc_2560C`, `loc_552F8`, `loc_31C0C` | Small panel pieces through `loc_52AE0`/`loc_522E4`. | 3, 4, 2, 1, 2 |

### Text

| Label | What it does | Calls |
|---|---|---|
| `loc_358D0` | Draw a string. `eax` text, `edx` dest buffer, `ebx` stride, `ecx` x; stack: y, centring, two colours, font, flags. Glyphs (font pointers `loc_229790`, 3-byte glyph records `loc_94538`, heights `loc_949D4`) are index pictures drawn with `loc_522E4`/`loc_5232D` through remap table 0, whose entries `0xFF` and `0xFE` are set to the two colours for the duration of the call and restored afterwards. | 319 |
| `loc_35880` | Text width. | 2 |
| `loc_36090` | Draw a number (formats, then `loc_358D0`). | 166 |
| `loc_362AC` (via `loc_3625C`) | Wrapped text box; darkens its background with `loc_36DFC` → `loc_52481`. | 2 (15) |
| `loc_35AB8`, `loc_35B60`, `loc_35F64`, `loc_36010` | Button captions and button drawing. | 10, 12, 8, 30 |

Text colours are always palette indices of the current screen.

### Cursor

| Label | What it does | Calls |
|---|---|---|
| `loc_674B0` | Build the cursor picture in `loc_93E74` from the sheet, or from an item picture when an item is carried. | 30 |
| `loc_67A28` | Save 42×16 pixels under the cursor into `loc_93E7C` (**reads the frame or page**), draw the cursor with `loc_522E4` (table 0, entry `0x17` forced to 0). | 4 |
| `loc_67848` | Restore the saved pixels. | 8 |
| `loc_67BF0`, `loc_673AC` | Hide and show; they bracket almost every drawing sequence. | 188, 168 |

The cursor is drawn by the main program, not by the mouse interrupt.

### Tactical map

| Label | What it does | Calls |
|---|---|---|
| `loc_169E8` | Draw the visible map: per cell up to seven layers, each a tile program run through `loc_52DC8` into the canvas (stride `0x180`). Pointer tables: ground `loc_A8C48`, objects `loc_A8EBC`, more layers `loc_A92BC`, `loc_A9594`, `loc_A9658`, `loc_A9678`, item icons `loc_A6C48`. Cells not yet seen are skipped (left black) by the flags at `loc_93B4C`/`loc_93C4C`. | 1 |
| `loc_15E8C`, `loc_1626C`, `loc_1632C`, `loc_164BC`, `loc_1698C`, `loc_16E3C`, `loc_17098`, `loc_23A80` | Markers, cursors, path and other overlays, also tile programs. | — |
| `loc_165E8` | Draw a merc or enemy: `loc_52425` with the figure's remap table (`[fig+0x17B]`, +8 or `0x1B` in special states), see-through colour `0x18`, shadow colour `0x1C` through the darkening table. | 1 |
| `loc_163F8` | Draw 16×14 object pieces: `loc_52425`, see-through 0, shadow colour `0x17` (23). | 3 |
| `loc_176C8`, `loc_23B4C` | Finish the view: optional darkening of the whole view with `loc_52481` (flags `loc_93DBE`, `loc_9300C`), then copy canvas → page or frame with `loc_52AE0` (strides `0x180` → `0x140`). | 21, 7 |
| `loc_31C98`, `loc_320A0` | Team panel and overview map (4×3 "mini" tile programs). | 13, 4 |
| `loc_6630C` | Zooming copy of the canvas (float steps, `loc_52AE0` and `loc_52B7C`). | 2 |

**Tile programs.** `DAT\TILESn.DAT` is loaded unchanged to `loc_A8C48` (`loc_36EA0` → `loc_52E00`, up to `0x40000` bytes; the host makes that memory executable). It holds 1,327 entries: 669 tiles of 16×14, 624 mini tiles of 4×3, 34 raw bitmaps. A tile is a short machine-code routine made only of `mov byte/word/dword [edi+x], immediate`, `add edi, ebx` (next row) and `ret` (decoded in `temp\palette-conversion\convert-tiles.cjs`). The pixel values are immediates inside the code. These cannot be widened by changing a stride; they have to be re-generated or replaced by a data-driven blit.

### Animations (FLIC)

| Label | What it does |
|---|---|
| `loc_5B810` | Frame decoder; dispatches chunk types 4–16 through the table `loc_5B7DC`. |
| `loc_5B2D0`, `loc_5B3A4`, `loc_5B470`, `loc_5B628`, `loc_5B6E4` | Chunk decoders: byte run, line delta, word delta, black, copy. |
| `loc_5B0FC`, `loc_5B16C`, `loc_5B1C4` | The three places that store pixels: copy a run, fill a run with one byte, fill with a two-byte pattern. They write to the raster in the player record (`[rec]` pointer, `[rec+4]` stride). |
| `loc_5B248`, `loc_5B294` | Colour chunks: write the palette straight to the DAC ports. |
| `loc_5BFF8` | Set up a player record for the frame (`0xA0000`, 320×200). Used by the title (`loc_66604`), the script player (`loc_5D2D4`) and `loc_3B03C`. |

The figures on the tactical map come from FLIC files too (`DAT\0.DAT` … `9.DAT` hold entries such as `F_DRHAN0.FLC`), decoded into memory rasters.

### Effects that work on index values

| Label | What it does |
|---|---|
| `loc_66B18` | Title effect: steps every pixel of `loc_22ACEF` towards a target value by `inc`/`dec` of the index, then copies to the frame. Relies on a palette that is a brightness ramp. |
| `loc_66BE4` | Title effect: scrolls `loc_22ACEF` up one row and counts indices up or down. |
| `loc_52908` | Palette fade (section 3). |

### Reading pixels back

Found: `loc_52425` (shadow), `loc_52481` (in-place remap), `loc_467E4`/`loc_46850` (save rectangle), `loc_67A28` (under the cursor), 19 `loc_52AE0` calls with the frame as source, the frame → buffer page copies above, `loc_66B18`/`loc_66BE4`. All of them are copies or remaps. No routine was found that reads a pixel to decide something in the game.

## 3. Palette use

### Loading and setting

- Current palette: `loc_EDA08`, 256 entries of 4 bytes (R, G, B, unused), 6-bit values.
- `loc_53300` → `loc_53204`: read the 768-byte palette at the end of a named PCX into `loc_FA608` (values shifted to 6 bits). 18 calls, one or two per screen.
- `loc_52820`: convert 3-byte to 4-byte entries. 19 calls.
- `loc_52870`: wait for vertical retrace, write entries first..last to the DAC. 15 calls.
- `loc_2A990`: tactical palette from `MISC\tile%d.pal`.
- Screen mode: `loc_524E0` (interrupt `0x10`), 8 calls.

Each screen has its own palette, taken from that screen's background PCX (for example `aimscrn.pcx`, `viewisle.pcx`, `room.pcx`, `statbgnd.pcx`, `sunset.pcx`) or from the tile set.

### Fades

`loc_52908` (palette, optional output copy, denominator, from, to): scales all 256 entries by level/denominator and writes them to the DAC once per retrace. 55 calls in 29 functions. Every screen change fades out and in with it.

### Cycling

`loc_528AC` / `loc_528DC` rotate a range of `loc_EDA08` up or down; `loc_52870` then writes that range.

| Where | Range |
|---|---|
| Tactical main loop `loc_107BC` | `0xAC`–`0xB2` and `0xA5`–`0xAB` |
| `loc_427B4`, `loc_432F4` (map screens) | `0xD7`–`0xDA`, `0xDB`–`0xDE` |
| `loc_4C26C` (office) | `0xE1`–`0xEF` |
| `loc_29F44` (`sunset.pcx`), `loc_2A268` (`sunrise.pcx`) | 3–`0xFF` / 3–`0xFE`, nearly the whole palette |
| `loc_5D2D4` (script player) | ranges from the script |

### Remap tables

`loc_371BC` reads `0x2200` bytes (34 tables of 256 bytes) from `DAT\JAGGED.DAT` to the 256-aligned block at `loc_E8D00`; `loc_E8C48` is an array of 34 pointers to them.

| Table | Use (as far as the code shows) |
|---|---|
| 0 | Working table, identity except for entries the callers set for one call: `0xFF`/`0xFE` text colours (`loc_358D0`), `0x17` item shadow (`loc_46750`) and cursor (`loc_67A28`), `0x1B` (`loc_46A4C`, `loc_254F0`), 1 line colour (`loc_46C44`). |
| `[fig+0x17B]`, +8, `0x1B` | Figure colours on the tactical map (`loc_165E8`): which table depends on the figure and its state. |
| `0x1C` (28), selected by `loc_284F08` | Darkening table of the current tile set, rebuilt by `loc_2A9FC` from `MISC\tileset%d.lst`. Used for sprite shadows (`loc_52425`), for darkening the whole view (`loc_176C8`, `loc_23B4C`) and text boxes (`loc_36DFC`). `loc_4C304` switches `loc_284F08` to `0x1F` for the office. |
| 29 (`loc_E8CBC`) | Patched in place by `loc_371BC` and `loc_2A9FC`. |
| 30 (`loc_E8CC0`) | Greys out a portrait (`loc_21648`, dead or absent merc). |

### What each means in true colour

| Index technique | In a true-colour frame |
|---|---|
| Per-screen palette | No longer a limit if pixels carry their own colour. Index pixels still need the palette of their screen. |
| Fade | Scale the colour of each pixel by the fade level. The level has to be told to whoever composes the frame (two values inside `loc_52908`). |
| Cycling | Only meaningful for index pixels. True-colour art in those ranges would stop animating, so pixels with an index in an active cycling range must keep using the palette. |
| Remap to another index (figure colours, text colours, line colour) | The result is an index; show it through the palette, or define a colour transform per table (for figures: recolour marked regions of a true-colour sprite). |
| Darkening table | Multiply the colour by a factor (can be derived from the table: palette colour of table[i] against palette colour of i). |
| Greyscale table | Convert the colour to grey. |
| Colour keys 0, 23, 24, 28 | Become "see-through" and "shadow" marks: an alpha value or a mask beside the colour. |
| Index arithmetic (`loc_66B18`, `loc_66BE4`) | Stay palette effects; they have no colour meaning. |

## 4. Assets and where a PNG could take over

| Asset class | Format and loader | Draw path | Substitution point |
|---|---|---|---|
| Still pictures: backgrounds, panels, portraits (`<n>` in `MAIN.DAT`), `faces.pcx`, `item%d.pcc`, sheets | PCX/PCC entries in `.DAT` archives; `loc_532BC` → `loc_52F9C` | Decoded into a buffer, then `loc_52AE0`, `loc_522A0`, sheet helpers | One place: after `loc_52F9C` has decoded entry "name" into (dest, stride), fill the same rectangle from a PNG. 68 call sites are covered by that single hook. |
| Item pictures | Raw rows in `DAT\INV.DAT` (pointer table `loc_1163CC`), added pictures in host arrays (`guest_pic_ptr`, `host-mods-pictures.c`) | `loc_46750`, `loc_674B0`, inventory code, all through `loc_522E4`/`loc_52AE0` | The host already owns the pointer table for pictures ≥ 118 (`PICPTR`); colour for these comes from `game\data\pictures\<n>.png`. |
| Small faces of added mercs | Host array `guest_extra_faces` (`host-mods.c`) | as `faces.pcx` | `game\data\portraits\<n>-face.png`. |
| Fonts | `JA_SMALL`, `JA_M_ENG`, `JA_BIG` `.FNT`: index glyphs | `loc_358D0` | Colours come from the palette at draw time. Smooth (anti-aliased) fonts would need a glyph coverage value blended in the text blit. Not needed for "more colours". |
| Tiles | Tile programs in `TILESn.DAT`, palette `TILEn.PAL` | `loc_52DC8` | Replace the `call esi` in `loc_52DC8` by a data-driven tile blit (the tile's pixels and mask decoded once at load, as `convert-tiles.cjs` does), or re-emit each program. PNG sheets exist in `game\art\modern\tiles\`. |
| Figures | FLIC animations in `0.DAT`…`9.DAT`, decoded to memory | `loc_165E8` → `loc_52425` | After decoding; needs a rule for the recoloured clothing regions. The memory layout of the decoded frames was not traced. |
| Face and screen animations, intro | FLIC (`SANIM.DAT`, `TITLE.DAT`, `ENDGRAPH.DAT`, …) | `loc_5B0FC`, `loc_5B16C`, `loc_5B1C4` | Per frame after decoding (frame PNGs exist in `game\art\modern\flic\`), or leave as palette pictures. |
| Explosions, terrain, XRA | `EXPLODE.DAT`, `TERRAIN.DAT`, `XRA.DAT` | not traced | Not exported as images yet (`art-assets.md`). |

## 5. Options

Numbers used below: about 30 pixel-writing routines, about 27 inlined page copies, about 1,000 call sites that compute byte offsets into pixel buffers, 34 remap tables, 55 fade calls, 10 cycling calls.

### (a) Make every buffer 32-bit and convert every routine

- Every routine in section 2 changes element size.
- Every buffer grows fourfold and must move out of the data segment (they are static arrays). The pointer variables make that possible, but the call sites add byte offsets (`y*320 + x`) and pass byte strides. Either about 1,000 call sites are rewritten, or the routines treat the pointers they receive as "logical" addresses and translate them, which is the mechanism of option (c) anyway.
- Indices are gone from the buffers, so all of section 3 must be redone at once: remaps as colour transforms, keys as alpha, fades and cycling in the composer, the two index effects rewritten, tile programs re-generated, FLIC output converted through the palette at decode time (palette changes after that no longer affect drawn pixels, which breaks cycling and fades unless redone).
- There is no working intermediate state: the first picture appears only when everything is converted. The existing replay tests (byte-identical 8-bit captures) stop being usable.
- Effort: the largest of the three; I would expect several times the whole of option (c). Risk: high.

### (b) Keep indices, add a palette-number plane

- Each pixel gets a second byte naming the palette it belongs to; the composer shows `palette[id][index]`.
- Plumbing is the same as in (c): every routine writes two planes.
- Each asset stays at 256 colours and needs a registered palette. Remap tables are built for the game's palettes and are meaningless on an index of a foreign palette, so remapped pixels need the same special handling as in (c).
- Effort: about the same as (c). Gain: less (no real true colour, no alpha, no smooth scaling later).

### (c) Recommended: keep the 8-bit planes, add a true-colour twin plane

Principle:

- Every pixel buffer keeps its 8-bit content and meaning. Nothing the game computes changes.
- Each registered pixel buffer has a twin of 32-bit entries, one per byte: `R, G, B, index`. A twin entry is valid when its stored index equals the byte in the 8-bit plane. So a routine that has not been converted yet, and overwrites a pixel with a different index, makes the true colour disappear by itself.
- Routines that copy pixels copy the twin entries too. Routines that create palette-only pixels write a twin entry that cannot match.
- The host composes the window frame: for each of the 64,000 pixels, the twin colour (scaled by the fade level) if valid and not in an active cycling range, otherwise the palette colour of the index. It presents a 32-bit image instead of the 8-bit one.
- True-colour sources: the PCX hook and the host's own picture arrays fill twins from PNG files in `game\data\`. The 8-bit plane still gets the palette-reduced picture (what the data loader produces today), so every index-based effect has something sensible to work on.
- Finding the twin: the routines receive plain pointers. A host function maps a guest address to its twin through a page table (one entry per 4 KB page; 4 MB). Register the whole data segment (about 2.8 MB, twin about 11 MB), the frame at `0xA0000`, and host arrays that hold pictures. No call site changes.

Properties:

- Incremental: the first stage already shows portraits and item pictures in full colour; unconverted routines degrade to today's look, not to garbage.
- The 8-bit frame stays bit-identical, so the replay harness (`testing-with-saves.md`, byte-identical captures) keeps proving that game behaviour is unchanged.
- Fades, cycling, remaps and index effects keep working because indices are still there.

Known weak point: a stale twin entry whose index happens to equal the new index shows the old true colour. Within one screen that colour is close to the palette colour (it was reduced to that index). Across screens it can be wrong. Remedies are in stage 1 and it goes away as routines are converted.

Effort: stage 1 is small (5 routines, the page copies, host work). The full plan touches every routine in section 2 once, each with a small, uniform addition. Risk: low to medium, and visible per stage.

### 16-bit instead of 32-bit

No advantage on this host: memory and speed are irrelevant at 320×200, and 16 bits leave no room for the index or an alpha value in the twin entry.

## 6. Work plan for option (c)

Each stage ends with: replay test still byte-identical on the 8-bit frame, and a visual check of the screens named.

### Stage 0: twin memory and composer (no visible change)

- Host: twin page table, registration of the data segment and the frame, twin entries initialised to "no match".
- Host: compose a 32-bit frame from index plane + palette + twin; present it (`StretchDIBits` with a 32-bit image; `HostMenuPaint` and `capture_frame_to` adapted; the 8-bit capture kept for tests).
- Game: `loc_52908` stores its current level and denominator in two host variables per step; `loc_52870` reports the range it writes (full range = level 1/1; a partial range marks those indices as cycling).
- Debug switch in the host: show only valid twin pixels, to find stale ones.
- Touched: `loc_52908`, `loc_52870`, `host.c`.

### Stage 1: portraits and item pictures in full colour

- `loc_52F9C` (end of decode): call the host with entry name, destination, stride, width, height. The host fills the twin from a PNG if one exists for that name, otherwise marks the rectangle "no match".
- `loc_52AE0`: copy twin entries with the pixels.
- The 27 inlined page copies: replace each sequence by a macro that also copies the twin (same text patch for all).
- `loc_522A0`: copy the twin for pixels that are not see-through.
- `loc_522E4`, `loc_5232D`: copy the twin when the table leaves the pixel's index unchanged; otherwise write "no match".
- `loc_52AB4` and the roughly 15 buffer clears through `loc_756A0`: write "no match" (a macro at those sites, or a test inside `loc_756A0` for registered memory).
- Host: twins for the item picture data (`loc_1163CC` targets and `guest_pic_ptr`) and the added faces, from `game\data\pictures` and `game\data\portraits`.
- Stale-twin remedy: when a fade reaches level 0, mark the frame, the off-screen page and `loc_22A4EF` "no match" (check on each screen that the fade-out really precedes the redraw).
- Check: A.I.M. screen, team panel, inventory, an item carried on the cursor (the cursor path uses `loc_52AE0` and `loc_522E4` only), dead-merc portrait (still greyed by `loc_52481`, shown from the palette at this stage).

### Stage 2: all interface art

- With stage 1, every PCX-loaded picture (backgrounds, panels, sheets) already carries true colour wherever a PNG is supplied; this stage is supplying art and fixing what looks wrong.
- `loc_52481`: darkening and greyscale as colour transforms on the twin (factor from the table, or grey), index plane as today.
- `loc_52B7C`/`loc_524B9`, `loc_523CE`, `loc_52C98`: carry the twin.
- `loc_46750`, `loc_67A28`: the item shadow colour 23 as a blend with the background twin instead of "no match" (optional).
- Check: office, map, statistics, inventory, save/load, text boxes over pictures.

### Stage 3: tactical map

- `loc_52DC8`: draw tiles from decoded pixel and mask arrays plus twin colour (from `game\art\modern\tiles` or replacements) instead of running the tile program; or keep `call esi` for the index plane and add the twin from the decoded arrays. Decode at `loc_36EA0` time.
- `loc_52425`: carry the twin for unchanged indices, shadow as darkening of the destination twin, remapped (clothing) pixels through the palette. True-colour figures need a recolour rule first; until then figures stay palette pictures over a true-colour map.
- `loc_176C8`, `loc_23B4C`: covered by `loc_52481` and `loc_52AE0`.
- Cycling ranges `0xA5`–`0xB2` stay palette-driven (stage 0 rule), so animated tiles keep moving.
- Check: several tile sets, shadows, darkened view, scrolling, overview map, explosions.

### Stage 4: animations and what is left

- `loc_5B0FC`, `loc_5B16C`, `loc_5B1C4`: write "no match" (or true-colour frames from PNG per frame, if wanted).
- `loc_66B18`, `loc_66BE4`, the script player `loc_5D2D4`: "no match" after their page copies; they remain palette effects.
- Smooth fonts in `loc_358D0`, if wanted.
- Remove the stage 1 fade-out remedy once every writer maintains the twin.

### Later, not part of this goal

- Screens without any palette dependence (interface colours as fixed colours instead of indices).
- Higher resolution: the twin scheme extends to k×k twin entries per logical pixel, so art could be sharper than 320×200 while the game keeps working in 320×200 coordinates. Every copy routine would then move k×k blocks, and scaled or half-size blits need their own rule. It interacts with this work only in the layout of the twin and the composer; decide before stage 2 whether to leave room for it.

## 7. Risks

- **Another session edits `host.c`** and the build scripts; the composer changes the presentation path it is working on.
- **Stale twin pixels** before all writers are converted (described under option (c)).
- **Presentation is not synchronised with drawing.** The composer reads two planes that the game updates one after the other; a frame can show a pixel between the two writes. Same class of tearing as today, slightly more visible. A lock is not possible without changing when the host presents.
- **Tile programs**: replacing `call esi` changes the hottest drawing path; the data-driven blit must reproduce clipping at the canvas margins exactly (the programs do not clip; the margins exist for that).
- **Figures**: true colour conflicts with the table-based clothing colours; needs a design decision, not just code.
- **Host-side picture memory** (pictures ≥ 118, added faces) lies outside the data segment and must be registered for twins, or its pixels are index-only.
- **Listing patches by text**: the page-copy sequences are identical text in many places; each patch must check the number of replacements, as the existing `patch-*.ps1` scripts do.

## 8. Not determined

- Whether any pixel access hides behind a pointer kept only on the stack; the scan followed registers and simple stack slots. The self-invalidating twin tolerates a missed writer.
- Parts of `seg01.inc` are undecoded bytes (`db` runs inside the code, for example at `loc_5C0E0`); code there was not reached by the recompiler and was not examined.
- The meaning of each of the 34 remap tables beyond the uses listed, and the exact rule that picks a figure's table.
- The memory layout of decoded figure frames (`loc_AA07C` tables) and how `EXPLODE.DAT`, `TERRAIN.DAT` and `XRA.DAT` pictures are drawn.
- Which screens rely on a fade-out before redrawing (needed for the stage 1 remedy).
- Nothing was run; all statements come from reading the listing and the host source. Effort figures are estimates.
