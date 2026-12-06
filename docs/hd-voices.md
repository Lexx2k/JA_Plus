# HD character voices

The stock cast uses the original game recordings. Custom voice sets automatically play their HD recordings at full quality when available.

- `game/data/voices/` holds the game's existing loose voices. The original JA recordings also play from their original archives.
- `game/data/voices/micky/` holds Micky's subtitles, original speech and price WAVs.
- `game/data/voices/custom/<male or female>/<pack>/hd/` holds the custom voice's HD WAVs. Keep the shared subtitles in the pack folder and copy the entire folder to install it. The game discovers the cues at startup. Packs that supply SD recordings can use them as fallbacks for cues without an HD recording.
- `game/data/music/hd/` holds the HD music tracks used by `hdMusic`. The original soundtracks stay in their game archives.

For stock voice experiments, use `editor\tools\build-hd-voices.cmd --output source/resources/voice-backups/stock-hd` with the local VoiceStudio runtime. It uses the original GOG voices, the extracted disc and the current loose voices. The script resumes from existing Ogg files. Use `--speaker merc-23` for Tex, `--limit 10` for a small batch, or `--index-only` to refresh the index without generating audio. An optional stock voice pack takes effect after its files and index are installed under `game/data/voices/` and the game is restarted.

The speech references are cleaned before synthesis. Name callouts, nonverbal battle sounds, and clips without a usable transcript are cleaned from their existing recordings. Name callouts keep their exact pronunciation, timing, and clip length. Use `--refit-names` to restore them again without generating other lines. The game uses the same sample handles for HD playback, including for interrupted lines and Micky's spoken prices.
