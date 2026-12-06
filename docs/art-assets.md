# Artwork and PNG overrides

The fullscreen tactical toolbar uses `game/data/menu/tactical-toolbar-wings.png`, a 1024×14 strip. The left and right halves extend out from the centered controls as the display widens. An 8-bit indexed export can use the original `TSTRIP.PCC` palette directly. An RGB export is matched to that palette when loaded so it follows the game's fades and lighting.

The PNG export is under `game/art/modern/`. The corresponding original files and an archive entry manifest are under `game/art/extracted/`. Exported images keep their source pixel dimensions. The editable exports are local files ignored by Git.

| Folder in `game/art/modern/` | Content | Verification |
| --- | --- | --- |
| `pcx/` | 376 still images and sprites | Every pixel index and palette entry was compared with the decoded source. Windows GDI+ opened all outputs. |
| `flic/` | 5,011 indexed frames from 148 animations | Every PNG matched the decoded frame. The ring frame of each animation matched its first frame. Per-animation JSON records timing and pixel aspect ratio. |
| `tiles/` | 13,270 tile entries across 30 PNG sheets | The sheets preserve source pixels and per-pixel coverage. Matching index sheets preserve exact palette indices. JSON records the sheet coordinates. |
| `palettes/` | Ten VGA palette sheets | The PNG colors round-trip to the original 6-bit RGB values. |
| `fonts/` | Three indexed font strips and glyph geometry | Every index byte matched the original font. The game supplies font colors at runtime. These sheets use a neutral palette for preview. |
| `menu/` | The edited menu fallback sprite | The PNG preserves the edited indexed pixels and palette. |

The original PCX and FLIC assets retain their 256-color palettes. No resize, quantization, or lossy compression was applied to these exports. Transparent tile sheet pixels correspond to positions that the source tile draw commands leave unwritten. The trailing raw tile bitmaps preserve all stored pixel values with no inferred color key. Game data without a validated image representation, including the terrain, XRA, and explosion data files, remains in its original format under `extracted/`.

## Active main menu files

The Windows launcher reads two loose, 8-bit indexed PNGs from `game/data/menu/`. Keep the original index assignments when editing these PNGs. The game uses its VGA palette to display the indices and apply fades.

- `sky.png` is the original 320 × 200 sky, identical to `game/art/modern/pcx/install/DAT/OFFICE.DAT/MAINMENU.png`.
- `labels.png` is the 190 × 132 sprite sheet. The upper 66 rows contain the resting states and the lower 66 contain the highlighted states. Each state contains three 22-pixel strips. Both versions of the exit strip preserve the original **EXIT** artwork and use the corresponding sky pixels where **TO DOS** appeared.

The host loads both files through Windows Imaging Component and passes the complete images to the game's original menu renderer. The renderer selects the label state and draws the cursor. The host presents the finished frame through a back buffer at the window size. Other screens still load their original art.

Extraction and conversion scripts and verification logs are under `temp/sr-probe/windows-host/`, `temp/art-conversion/`, `temp/animation-conversion/`, and `temp/palette-conversion/`. Photoshop was not used for verification. The outputs were checked with PNG decoders, including Windows GDI+ for stills, animations and glyph strips.

## Metavira overview

The editor uses the original 320 × 146 indexed image from `DAT/MAIN.DAT:MAP.PCC`. It reads the existing export at `game/art/modern/pcx/install/DAT/MAIN.DAT/MAP.PCC.png` when available and otherwise decodes the installed archive. Both paths produce the same PNG for the supplied installation.

The original campaign hit test at `loc_41410` establishes row-major sector numbering. The editor aligns its hitboxes to the standalone image, whose grid starts at pixel (5, 3). The 11 vertical dividers are 31 pixels apart and the seven horizontal dividers are 23 pixels apart. Sector 1 is at the top left and sector 60 is at the bottom right. The artwork remains an independent image beneath the interactive hitboxes.
