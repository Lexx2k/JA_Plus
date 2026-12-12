# Drop-in mercs

Put each merc in a separate folder under `game/data/mercs/`. Use the lowercase nickname for the folder if you like. The `id` in `merc.json` identifies the merc in campaign saves, so keep that ID when you rename the folder or update the pack.

```text
game/data/mercs/raven/
  merc.json
  stringtable.xml
  portrait.png
  portrait-face.png
  voices/
    stringtable.xml
    aim/
    day/
    pst/
    rel/
    battle/
    names/
```

In the editor, use **Mercs → New merc** and enter a permanent ID such as `myteam.raven`. Edit the profile, choose a portrait, and use **Save to game**. The editor writes the pack folder and its profile stringtable. Copy that folder to share the merc.

The profile uses the fields from `mercs.json`, with a string in `id`. Use lowercase letters, digits, periods, underscores and hyphens. A pack can use a permanent ID in relationship fields such as `likes` and `refusesToJoin`. Existing numbered mercs can still be referenced by their numeric IDs.

For example, Triage's `merc.json` includes these fields.

```json
{
  "likes": "japlus.spanner",
  "likedBy": [54]
}
```

Triage likes Spanner if his ID is bound in the campaign. In a new game with only Triage installed, that field resolves to nobody. The optional `likedBy` array asks original A.I.M. mercs (IDs 0–59) to like the pack merc while the pack is installed. Here, Mitch (54) likes Triage. An existing friendship takes priority. If several packs request the same free slot, the first permanent ID in alphabetical order wins. The game applies this to the live relationship table without rewriting the other merc's profile. The other merc keeps their own dialogue.

Use the local stringtable for `name`, `shortName`, and `biography`. Each field in the JSON holds the corresponding `STR_JAP_...` key. Add languages as sibling elements under the same key. Set the optional `JA_LANGUAGE` environment variable to the element name, such as `German`. A missing or empty translation falls back to English. The English game font uses transliterations for accented Latin-1 characters in profiles, and the original name length limits still apply.

```xml
<Project name="Merc">
  <Key ID="STR_JAP_MERC_SHORT_NAME">
    <English>Raven</English>
    <German>Rabe</German>
  </Key>
</Project>
```

The large portrait can be a 148×69 sheet or a 56×50 face. The optional 28×29 `portrait-face.png` is used on the tactical screen. Without it, the game derives the small portrait from the large one.

Unique voice sets go in `voices/` inside the pack. To use a shared set, put it in `game/data/voices/mercs/<key>/` and set `voiceSet` to that folder name in the profile or editor.

For HD speech, put the cue folders under `voices/hd/` and keep the stringtable in `voices/`. Triage and Spanner use 24 kHz mono 16-bit PCM WAVs. The game prefers the HD recording of each cue and can use standard recordings for the remaining cues. In `rel/`, 00 is a hiring exception for a friend, 01 is the reaction to losing that friend and 02 is the warning about a blocked shot.

Put subtitles in the voice folder's `stringtable.xml`. Use keys such as `STR_JAP_VOICE_AIM_7`, `STR_JAP_VOICE_DAY_5`, `STR_JAP_VOICE_PST_0`, and `STR_JAP_VOICE_REL_1`. The number matches the leading number of the WAV in the corresponding archive folder. A cue with text and no WAV plays as silence with a subtitle. A missing cue can fall back to the existing merc specified by `speaksAs`.

The custom voice picker accepts `STR_JAP_VOICE_NAME` for the display name. Voice generation tools read battle scripts such as `STR_JAP_VOICE_BATTLE_OK`. Numbered voice sets and Micky use `JA_LANGUAGE` for optional translation tags. Custom voice sets can also use the existing `voiceLanguage` setting. Missing translations fall back to English.

A.I.M. uses a 256-entry ID space, with some IDs reserved for engine and portrait use. The game restores the assignments in a campaign before assigning free slots to newly installed packs. It retains a missing merc's assignment. For hired mercs, the campaign also contains the gameplay profile and both portraits, so those remain available after the folder is removed. Reinstalling the pack restores the voice assets.

The shipped Deadly Games packs in `game/data/mercs/` retain their original slots so existing saves keep the same mercs.
