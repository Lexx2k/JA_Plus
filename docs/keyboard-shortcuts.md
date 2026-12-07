# Jagged Alliance Plus keyboard shortcuts

Windows game reference  •  3 December 2026

**Settings → Controls** groups related screens under a shared heading. Highlight an action to see its exact screen in the help strip. Keyboard navigation skips the section headings. Each action has room for a primary and a secondary shortcut. Click either cell to assign a key. Hold the modifiers and press the main key to record a combination such as Ctrl+A. Click the action name for more options. Choose **Add** or select an existing key and press the new shortcut. **Clear** removes one key. **Reset** restores that action, and **Restore all defaults** resets the full list. If the key is already assigned in the same context, the usual **No / OK** popup names the actions. **OK** moves the key and **No** keeps both assignments.

The eight **Select merc** bindings also select whose inventory is open. **Menu left** and **Menu right** cycle mercs in equipment screens, flip A.I.M. dossiers, and adjust values in Options. Open Sector Stash uses one binding on the guard map, deployment map and stash screen. Under **Menus and general**, **Previous row**, **Next row**, **Previous page**, **Next page**, **First row**, and **Last row** share their bindings across menu lists. On single-page choice menus, Page Up and Page Down select the first and last entries. **Close menu** goes back or closes the current menu, including custom merc creation and the save and campaign lists.

In **Menus and general**, **Answer Yes** confirms prompts, finishes morning assignment, accepts Micky’s offer amount, enlists a custom merc, and opens a selected save slot or campaign. **Y** works in all these contexts. The **Enter / Space** binding uses Enter in ordinary confirmations, enlistment, morning assignment and Micky’s amount prompt, Enter or Space for save slots, and Space for campaigns. Overwrite and delete confirmations require Y by default. While editing a save name, printable keys type into the name. **Answer No** declines prompts and enlistment with N. It also dismisses message panels, where the default N binding accepts Enter as well. Tab navigation, name-field editing and numbered load slots are fixed interface shortcuts.

**Activate selection** uses Enter in the main menu, Options, and custom merc creation. **Show version** uses V in Tactical, A.I.M., and the office. **Saves and campaigns** groups Quick-save (Alt+S in Tactical and the office), Quick-load (Alt+R or Alt+L in Tactical), and the save and load lists (F11 and F12 in Tactical). **Replay last message** uses Shift+L in Tactical, A.I.M., preparation, and the guard map. The last three also accept L. In Tactical, L activates Look.

Use **Settings → Sound → Subtitles** to show or hide speech text.

The game stores changed actions in `keybindings.json` beside `settings.json`. An empty list means the action is unbound. Keys are saved by physical scan code and shown using the current keyboard layout. The tables below describe the shipped defaults.

Use the section for the screen you have open. A key can change meaning between the field, inventory and morning preparation.

## Tactical controls

| Key | Action |
| --- | --- |
| F1–F8 | Select the merc in squad slot 1–8. With Quick Select off, the first press locates the merc and the second selects them. Press the key for the lead merc to select them alone. |
| Space | Select the next available merc. |
| Key below Esc (German ^ / US grave accent) | Select all available mercs in the current sector during real-time play. The current merc keeps the lead if eligible. |
| Left Ctrl + F1–F8 or Left Ctrl + portrait click | Add or remove that merc from the group selection in real time. |
| Alt + portrait selection | Keep the camera in place while selecting a merc. |
| F9 | Toggle personal sight. Show how many enemies the selected merc sees and limit the display to those enemies. |
| Enter | In combat, cycle through visible enemies and mark each briefly with a red beacon. |
| D | End the turn. With Real Time Until Contact enabled, request turns in a hostile sector while in real time, except in sector 1. |
| P | Pause. Any key resumes play. |
| C | Compress time while the sector is clear. Mercs continue walking. Press a key or click to stop. |
| Esc | Cancel an order or action, stop and deselect the selected group, or stop auto-bandaging. |
| A | Abort the day. |
| I / S | Open the selected merc’s inventory / show squad statistics. |
| L | Enter Look mode. Click a tile to face it. A crouched merc stands to turn, then crouches again if they have at least 2 AP left. If the merc already faces that direction, the click raises their firearm. Right-click or Esc cancels Look. |
| Shift + L | Replay the last tactical message. |
| M | Open the island guard-management map. |
| T | Toggle between full trees and stumps on the tactical map. The game remembers the setting. |
| Shift + T | Open traversal. Use N, E, S or W to choose a border, or Esc to cancel. |
| X | Swap with the adjacent merc under the pointer if both can make the step. |
| Z | Inspect the ground item or sign under the pointer. |
| O or F10 | Open Options. |
| Print Screen (Druck) | Save the game view as a PNG in the `screenshots` folder beside the executable. |
| V / Alt + X | Show the inherited DOS version message / request to exit the game. |

## Movement camera and sound

| Key | Action |
| --- | --- |
| Arrow keys | Scroll the tactical map. |
| Destination click with a group selected | Send the group toward the clicked tile. Mercs gather around it as space allows. |
| Y | Toggle sneaking for the selected merc. With a group selected, eligible members follow the leader’s new setting. Bootprints appear on their portraits. Injury cancels the toggle. A merc receiving first aid cannot enable it. |
| Shift + destination click | Force the move cursor, including over an item. Move the selected group in formation at the slowest walking pace, placing its center on the clicked tile where terrain permits. With one merc selected, issue a normal movement order. |
| Alt + destination click | Move backward while keeping facing. The quick-reference card gives Ctrl here. The full manual and the movement handler agree on Alt. |
| Alt + selected merc click | Toggle crouching. |
| Hold Ctrl | Force the hand cursor, including on the ground beneath a squad member. Left-click to use the object beneath a squad member. If the tile has nothing to use, the click interacts with the merc. Right-click inspects the tile. |
| Alt at the screen edge | Permit edge scrolling when Alt Scroll is enabled. |
| Page Down / Page Up | Crouch / stand up. With a group selected, all eligible members receive the order together. |
| Numpad 9 / Numpad 3 | Cycle forward / backward through sector overview, normal, wide and full layouts. |
| Tab | Switch between normal and the last wide or full view. In sector overview, toggle the automap overlay. |
| Insert | Show the quick automap for the current sector. |
| Mouse wheel | Zoom in or out over the tactical field. Keyboard zoom starts unassigned. The widest tactical step fits the sector. One more zoom-out opens the sector overview. Zoom in to return. |
| 9 / 0 | Lower / raise music volume. The original DOS keys were − and +. |
| Comma / Period | Lower / raise effects and speech volume. Sir-tech corrected the printed volume bindings in the 1.13 notes. |

On a widescreen display, fullscreen tactical play shows extra terrain between the portrait columns. The sector edges limit the visible field. The sector overview and guard-management map keep their black side margins.

### Saving and loading

| Key | Action |
| --- | --- |
| Alt + S | Quick-save from the tactical screen or office. Each campaign keeps three quicksaves and replaces the oldest when all three slots are filled. **Safe Sectors Only** blocks tactical quicksaves while enemies remain in the sector. |
| Alt + R or Alt + L | Quick-load the current campaign’s newest quicksave from the tactical screen during ordinary play. Use the Load list to select an older one. |
| F11 / F12 | Open the current campaign's save / load list. In Load, **Games** goes up to the campaign list. Double-click a slot or press Y, Enter, or Space to save or load. Double-click a campaign or press Y or Space to open it. F11 and Settings → Save follow the same campaign rule as Alt + S. |
| Home / End, Page Up / Page Down | Go to the first or last row, or move one page through campaigns or saves. The mouse wheel and scrollbar work on both lists. |
| Up / Down | Highlight a row. Enter opens a save slot. Space opens a campaign. Esc goes back or closes the list. An occupied manual save asks for confirmation before overwriting. |
| Delete | In Load Game, select a save or campaign, then press Delete or click **Delete** at the lower right. The campaign prompt shows its name and save count. |

Overwriting a manual save, deleting a save, and deleting a campaign open the original **No / OK** popup over the current list. Click **OK** or press **Y** to confirm. **N** and **Esc** cancel and return to the same selection.

When you open Save or Load from Settings, **Esc** or **Cancel** returns to the same Settings tab and scroll position.

During tactical play, Settings → Quit returns to the main menu and Alt + X exits the application. Both use the same two prompts. At **Exit game?**, **No** returns to Settings or to the map, depending on where you started. **OK** proceeds to **Save day in progress?**. There, **OK** writes the current campaign’s quicksave, including in a hostile sector. **No** leaves the existing quicksave intact.

## Inventory and sector management

| Key | Action |
| --- | --- |
| Esc | Close tactical inventory once the pointer is empty. |
| F1–F8 | Switch to that squad slot in tactical inventory or the active sector stash. The stash requires the merc to be deployed in the sector. |
| Left / Right | Cycle through eligible mercs in tactical inventory, preparation gear, or the deployed sector stash. |
| Ctrl + left-click a pocket | Rotate a stack in tactical inventory or the bottom inventory bar. The next item becomes active. |
| Shift + left-click a stack | Pick up compatible items together, up to the item’s stack limit. |
| E in morning assignment | Empty the displayed merc’s equipment into the common pool. |
| S in preparation | Offer the item on the pointer to Micky when he is buying. In his amount prompt, Y or Enter accepts and Esc cancels. |
| Left Ctrl + item click | Quick-transfer between the selected merc and the preparation pool or local sector stash. |
| I on the pre-deployment map | View the hovered sector's known ground items, even before placing the team. |
| M in tactical merc inventory | Open the current sector’s inventory for the displayed merc. Uses the Guard map binding. Close the stash to return to the merc’s inventory. |
| I on the guard map | Open the stash of the sector under the pointer. The squad can transfer items locally and inspect other sectors remotely. |
| Esc on the tactical guard map | Close the map and return to the tactical view. |
| I or Esc in the stash | Close the stash once the pointer is empty. I uses the Open Sector Stash binding. |
| Y or Enter in morning assignment | Finish or leave the assignment screen once the pointer is empty. |
| L or Shift + L | Replay the last message on the A.I.M., preparation and guard-map screens. |

### AIM recruitment and the office

| Key | Action |
| --- | --- |
| Left or Page Up | Browse to the previous A.I.M. dossier. |
| Right or Page Down | Browse to the next A.I.M. dossier. |
| Esc | Leave A.I.M. |
| V | Show the DOS version message on the A.I.M. or office screen. |

## Menus and custom merc creation

| Key | Action |
| --- | --- |
| Up / Down and Enter | Highlight and select an entry in the main menu and new-game choice lists. |
| Esc during the intro | Skip the intro. |
| Y or Enter / N or Esc | Accept / decline a standard original yes/no prompt. |
| N, Enter or Esc | Dismiss message and briefing panels that accept keyboard dismissal. |

### JAPlus Options

| Key | Action |
| --- | --- |
| Tab / Shift + Tab | Move to the next / previous settings tab. |
| Up / Down | Move one setting at a time. |
| Page Up / Page Down | Move one page at a time. |
| Home / End | Jump to the first / last setting. |
| Left / Right | Decrease / increase the highlighted value. Either direction toggles a switch. |
| Enter | Advance the highlighted value or toggle the switch. |
| Esc | Close Options. |
| Y or Enter / N or Esc | Accept / decline the Options confirmation. |

### Custom merc creation

| Key | Action |
| --- | --- |
| Tab | Switch between name and nickname on the identity page. |
| Backspace | Delete the last character in the active name field. |
| Enter | Move from name to nickname, continue from later fields or pages, or enlist on the final confirmation. |
| Esc | Exit custom merc creation before enlistment. |
| Y / N | Enlist / cancel on the final confirmation. |

## Recovery and developer controls

| Key | Action |
| --- | --- |
| Ctrl + F | If tactical play stalls on a non-player actor, run the turn-transition routine and re-enable Done. During a player merc turn the command has no effect. |
| Hold Ctrl and type B A L D | Enable developer mode on the tactical screen. The commands below use this mode and several alter campaign state. |
| Alt + E / Alt + Q | Toggle enemy display / roof display. |
| Alt + L | Heal the selected character in developer mode. In regular JAPlus play this key quick-loads. |
| Ctrl + R | Refill eligible squad members’ held guns. |
| Ctrl + T | Relocate the selected character to the pointer tile. |
| K | Apply lethal damage to the character under the pointer. |
| Ctrl + O | Show opponent and sight diagnostics for the character under the pointer. |
| Ctrl + P | Cycle the debug character selection and show its status. |
| E / F / G | Show the pointed tile’s overlay IDs / structure ID / grid number. |
| @ | Invoke the structure-change routine on the pointed tile. The effect depends on its structure. |
| Shift + click a character | Invoke character inspection. |

### Original DOS scan codes

| Key | Action |
| --- | --- |
| Alt + F1–F8 | DOS merc-slot selection aliases. Native Windows handles modified function keys differently. |
| Ctrl + F1 | DOS developer toggle for combat-save permission. JAPlus real-time group selection uses Left Ctrl + F1–F8. |

### Verification sources

Original game: English DOS v1.13 dispatch table loc_13328, the installed manual and quick-reference card, and JA_113.TXT. JAPlus: source/patches and source/host, especially the group, save, stash, real-time, Options and custom merc handlers. This reference records a source audit. Individual bindings were not all exercised live.
