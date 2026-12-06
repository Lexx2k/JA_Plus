# Custom merc voices

Copy a voice folder into `data/voices/custom/male/` or `data/voices/custom/female/` and restart JAPlus. The folder name appears in that voice selector. Use the same name in both folders for two performances of one style. Keep the folder name and selector stable after creating a merc. The save identifies a voice by both. The selected pack must be installed for the merc to speak.

## Make a pack

Copy the bundled Cool folder from the appropriate selector and rename the copy. Give the new folder a short name (up to 63 bytes). Keep the cue numbers and battle filenames when replacing the recordings.

| File | Purpose |
| --- | --- |
| `lines.txt` | UTF-8 script and default subtitles. Optional for audio-only packs. |
| `day/22_gen.wav` | The sector-clear line played by the selector's PLAY button. |
| `day/` | Numbered field quotes 0–32. Use unsigned 8-bit mono PCM WAV at 22,050 Hz. |
| `battle/` | Move acknowledgements, reactions and efforts. Use unsigned 8-bit mono PCM WAV at 11,025 Hz. Omitted clips are silent. |
| `translations/de.txt` | Optional German subtitles and selector label. The language code matches the launcher setting. |

The bundled scripts list the cue numbers and include the battle transcript in comments. Keep quotation marks wherever they should appear in the game's quote window. Lines beginning with `#` are comments.

## HD recordings

Put higher quality WAVs under `hd/day/` and `hd/battle/` inside the same voice folder. For example, `male/Cool/hd/day/22_gen.wav` plays as the sector-clear line. Use the same cue numbers and battle filenames. The game accepts 16-bit or 8-bit mono PCM from 8 to 48 kHz. The bundled HD takes use 16-bit PCM at 24 kHz.

Restart after adding or updating a pack. The game prefers HD WAVs and uses the regular recording for cues without a matching HD WAV. Both can use the same subtitles and translations. Copy the whole voice folder to install or share a pack.

## Translate a pack

Add a matching language file under `translations/`. For example, `male/Cool/translations/de.txt` can contain:

```text
name = Gelassen
day 22 = "Alles ruhig. Daran könnte ich mich gewöhnen."
```

Set `"voiceLanguage": "de"` in the game's `settings.json` and restart. The `JA_VOICE_LANGUAGE` environment variable overrides this setting. Omitted entries keep their default text, and the recordings are shared across languages. Use characters supported by the game's single-byte font.
