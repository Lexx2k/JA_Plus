# Localizing JA Plus

The shared `game/data/stringtable.xml` holds the editable Plus text, including menus, tactical messages, item names and descriptions, and base merc names and biographies. Existing voice sets keep their dialogue in their own `stringtable.xml` files.

## Add a language

English is the default. Choose Deutsch under Settings → Game and restart to apply the change. You can also set `"language": "German"` in `settings.json` or set `JA_LANGUAGE` before launching. The environment variable takes priority.

To extend a translation, add a language element next to `English` under the same key. The element name matches the value in `settings.json`.

For example:

```xml
<Project name="JA Plus German">
  <Package name="Menus">
    <Key ID="STR_JAP_OPTIONS_SAVE">
      <English>SAVE</English>
      <German>Speichern</German>
    </Key>
    <Key ID="STR_JAP_NATIVE_9AE39">
      <English>Exit game?</English>
      <German>Spiel beenden?</German>
    </Key>
  </Package>
</Project>
```

The game uses the selected language element, then `English`, then the stock text in the installed game. Keep format parameters such as `%s`, `%d`, `%02d`, and `%%` in the same order. Keep substitution markers such as `MEMBER` and `$AMOUNT$` where they are used.

Stock text fields have byte limits in the original engine. The export lists each limit. The game skips native overrides that exceed their limit or change their format parameters and logs the key. German umlauts and ß use the glyphs in the original VGA fonts.

## Export the installed English text

Launch the game once with `JA_EXPORT_STOCK_TEXT` set to a new folder. For example, from the repository root in PowerShell:

```powershell
$env:JA_EXPORT_STOCK_TEXT = Join-Path $PWD 'stock-text-export'
Start-Process game/japlus.exe
Remove-Item Env:JA_EXPORT_STOCK_TEXT
```

The exporter writes shared native UI, sign, and wall-probe keys into `stringtable.xml` and original dialogue into `voices/<voice>/stringtable.xml`. The English source comes from the installed game. Use the export as a reference and add the keys you translate to the corresponding existing table. If a key already exists, add the language element under it. Existing catalogue files are preserved.

## Dialogue

Add dialogue translations to each voice set's own table under `game/data`.

| Dialogue | Table under `game/data/` |
|---|---|
| An original merc | `voices/5/stringtable.xml` |
| A shipped drop-in merc | `mercs/leon/voices/stringtable.xml` |
| A custom voice | `voices/custom/male/Bold/stringtable.xml` |
| Micky | `voices/micky/stringtable.xml` |
| Original campaign dialogue | `voices/briefing/`, `voices/jack/`, `voices/brenda/`, `voices/natives/`, and `voices/santino/`, each with a `stringtable.xml` |

Language overrides of stock dialogue change the subtitle. Stock recordings and artwork in the original game archives still use those archives. The existing `voiceLanguage` setting can select a separate set of custom merc voices. See [Merc packs](merc-packs.md) for voice cue naming and drop-in profile text.

## Audio and interface artwork

For loose voice files and interface PNGs, add a folder named after the language element, such as `German`. Put it directly inside the voice set or art folder. Beneath it, mirror the original filenames and subfolders. For example:

| Default asset under `game/data/` | German replacement |
|---|---|
| `mercs/leon/voices/day/00 sees enemy unnoticed.wav` | `mercs/leon/voices/German/day/00 sees enemy unnoticed.wav` |
| `voices/micky/speech/0.wav` | `voices/micky/German/speech/0.wav` |
| `menu/sky.png` | `menu/German/sky.png` |

Use the same file format and, for artwork, the same dimensions and palette format. Each missing replacement falls back to its default file. With English selected, the game loads the default files directly without looking for a language folder.

The German menu folder also holds 8-bit indexed PNGs converted from the original German `MAIN.DAT`. This includes `mappan.png` for the map footer and `panels.png` for the shared button sprites. Keep the original panel dimensions and palette indices when editing these files. The game encodes the PNGs in the original format when it builds its cached archive.

Language-specific VGA fonts go in `game/data/fonts/<language>/` under the filenames the English game requests. The German medium font is supplied as `fonts/German/JA_m_ENG.fnt`. The shipped small and large fonts already include the German glyphs.
