# JAPlus campaign scripts

Drop a text file ending in `.lua` into this folder and restart JAPlus. The game loads files in filename order. A later rule with the same ID replaces an earlier rule, and a later quest placement with the same quest and row replaces that row. The launch log names each loaded file and any errors. An invalid file is ignored in full.

- `00-shipments.lua` changes the four existing shipment schedules. Its optional crate lists replace the CD and map-editor contents for that shipment. Remove the long-comment markers around a list to enable it.
- `01-quest-locations.lua` controls the virus and kidnapping pairs and the headstone locations.
- `02-campaign-rules.lua` controls quest gates, the water supply sectors, and difficulty-dependent timing and penalties.
- `03-native-scenes.lua` controls which opening and ending movies play, Santino’s speech, optional campaign scenes, and a set of original story thresholds and rewards.

## Add an event

Save this as `90-welcome-cache.lua` to place a first-day cache on entry to Sector 60. Grid indices run from 0 to 3135 on a 56 × 56 grid. Pick a clear tile when placing a crate.

```lua
event {
    id = "welcome_cache",
    on = "sector_entry",
    day = 1,
    sector = 60,
    owner = "player",
    actions = {
        { type = "spawn_crate", grid = 976, item = 54, units = 2 },
    },
}
```

Events normally run once per campaign, and their IDs are stored in the save. Keep the ID when editing the same event. Use a new ID for a different event, or set `once = false` for one that should repeat. Each event can run up to sixteen actions in order. A file can define multiple events.

| Field | Use |
| --- | --- |
| `on` | `morning`, `debrief`, or `sector_entry` |
| `day`, `min_day` | Exact campaign day or earliest campaign day |
| `min_sectors` | Minimum number of player-controlled sectors |
| `sector` | Sector-entry trigger, using a displayed sector number |
| `owner`, `owner_sector` | Test ownership by `player` or `santino`. Defaults to the entry sector when `sector` is set. |
| `after` | Wait until a named one-time event has fired |

Omit a condition to match any value. When a regular action has no applicable location, use the phase for which that action is intended.

| Action type | Fields | Phase |
| --- | --- | --- |
| `spawn_item` | `grid`, numeric `item`, optional `units` and `condition` | Sector entry |
| `spawn_crate` | Same as `spawn_item`, plus optional crate tile code `crate` (defaults to 158) | Sector entry |
| `jack_quest`, `jack_debrief`, `brenda` | `cue` is a zero-based cue from the original voice table | Morning or debrief |
| `finish_campaign` | `ending = "victory"`, `"dismissed"`, `"defeat"`, or `"home_lost"` | Last action of a debrief event |

A script can also reroute an existing office cue, including the stock quest briefings and debriefs. For example, `replace_cue { speaker = "jack_quest", from = 79, to = 74 }` plays cue 74 whenever the game requests cue 79. Remove the test rule when finished.

## Original scenes

The bundled scene file shows the stock values. Removing it restores the stock defaults. A later Lua file can override individual entries by ID. For example, this skips the publisher film and warns the team on the second consecutive bad day before dismissal on the third.

```lua
scene { id = "publisher", enabled = false }
scene_rule { id = "dismissal_bad_days", value = 3 }
```

`replace_cue` also supports `cinematic` (INTQUOTE 0–79) and `wall` (WALQUOTE story cues 110–121). These change the cue played in each native scene. The native player still decides when to request a cue.

| Scene family | What still runs in native code or resources |
| --- | --- |
| Opening and closing films | The Metavira prologue, Jack and Brenda’s meeting, and Santino receiving the report share the original intro track. The victory farewell, dismissal, and defeat use the original ending tracks. Their animation, cue order, camera, skip behavior, and alternate farewell branches are in the original player and resources. Losing home uses the separate native message and exit. |
| Quest chains | Purifier recovery, both water incidents, Brenda’s lab, disappearance, search clues, escort, survival and death, the burial ground and headstone, virus spread and cure, and the journal’s lock, destruction, and recovery still use the original state transitions and map interactions. Lua edits their exposed timing, placement, rewards, and office cues. |
| Campaign office and economy | Capacity warnings, plant sabotage and repairs, route checks, native guide availability and map remarks, Dynamic Labs price changes after the initial negotiations, and performance and casualty debriefs still use native rules. Lua controls the exposed eligibility thresholds and office cues. |
| Tactical story scenes | The wall probe still selects lines using its native listening and quest conditions. Headquarters reinforcements, Santino’s staged demolition, the live or destroyed sapling, and victory eligibility run natively. Lua controls the interval before Santino can interrupt and whether he speaks. |

Lua runs at startup with the campaign registration functions. Registered events then run through the game using the existing item and dialogue routines. Restart the game after editing a script.

Use a new campaign when checking edits to stock quests or shipments that already ran in a saved campaign.
