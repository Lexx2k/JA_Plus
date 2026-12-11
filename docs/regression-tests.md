# Regression tests on the virtual clock

Written 2026-11-29 for stage 3 of `portable-source-plan.md`: every patch that is moved to C, and later the llasm build, is compared with the build before it, frame for frame.

## Virtual clock

`JA_VIRTUAL_CLOCK=<nanoseconds>` (`source\host\host-clock.h`) stops the host from reading real time. Every clock the host has (timer callbacks, frame cadence, probe event times, the BIOS tick, the DOS date and time, `host_ticks_ms` of the feature modules) reads a virtual time that only the game's timer checkpoints advance, by the given nanoseconds each; a read of the VGA retrace port adds 100 ns, because the game waits for the retrace in loops without a checkpoint. The sound mixer runs on the same clock instead of on the sound device's thread (nothing is played). The DOS date starts at 2026-01-05 12:00:00.

The high-resolution counter (`HostOsCounter`) counts 10 MHz in whole microseconds on the virtual clock on every system, as the Windows build always did (`host_virtual_counter`), whatever the real counter's frequency is: timer periods and due times are rounded in its units, and a finer unit (nanoseconds, as the POSIX layer had) moves timer callbacks to other checkpoints.

Nor does the desktop reach a run: the hidden window never has the focus, and both backends read the keyboard's state (Shift, Ctrl, Alt, Caps Lock, Num Lock, the left Ctrl of the Ctrl-clicks) only while their window has it. Until 2026-11-29 the Win32 backend read the left Ctrl key of the whole desktop (`GetAsyncKeyState`) and the lock keys: a Ctrl press in another program during a run turned a scripted right-click in the sector stash into a quick transfer, which looked like the llasm build parting from the x86 build "under load".

So a run with the same input, data and settings is the same run. The game passes about 600,000 checkpoints per second of real time, so 1600 ns keeps virtual and real time close; a run is then about four times faster than real time.

Measured: two runs of each scenario give byte-identical frames. The runs use `settings.json` of this folder (gameplay features on as played, a 640 x 400 window) through `JA_SETTINGS_DIR`, `game\data` through `JA_DATA_DIR`, a copy of the exe per run (the launcher's temporary copies next to the exe collided between runs) and `JA_HOOK_LOG`: `game.log` ends with the call count of every hook that ran (`source\host\host-hook.h`). A scenario with a line `# windows` also captures the composed window (frame N+500) for each capture of the game's picture.

## Scenarios

`source\tests\regress\scenarios\<name>.txt`: probe events (`JA_PROBE_EVENTS` format, virtual milliseconds, window coordinates = 2 × VGA coordinates). A first line `# save <folder>` copies a save set from `source\tests\saves` into the run's own write folder; a line `# env JA_NAME=value` sets a host test switch for the run.

| Scenario | What it covers | Frames | Virtual / real time |
|---|---|---|---|
| `combat` | intro skip, main menu, Continue, the combat save, Numpad 9 / 3 (view modes) | 9 (+9 window) | 47 s / 11 s |
| `combat-turns` | the combat save, three enemy turns (AI moves and fires), a move order, scrolling | 31 (+31 window) | 115 s / 28 s |
| `combat-fight` | the combat save, five rounds: Jimmy aims and fires at the enemy in view, then the enemies' turn | 36 (+36 window) | 217 s / 42 s |
| `zoom` | Combat save, numpad zoom, firing, scrolling, Numpad 9 / 3, enemy turn, zoom limit at the first sector boundary, Insert overview and return, zoom at pointer, Settings | 21 (+21 window) | 90 s / - |
| `saves-options` | Change Settings and volume, create a tactical save, load it with F12, cancel Settings Load, and dismiss the F11 overwrite prompt. | 18 (+18 window) | - |
| `options-screen` | the combat save; the settings screen (OPT): help strip, Real Time off and on, the four tabs, Sound FX with the right button, the Game list scrolled with the arrow keys, QUIT answered NO, DONE, F10, Escape | 15 (+15 window) | 62 s / 47 s |
| `options-quit` | Open and cancel the Settings Save and Load lists. Click Quit, accept the original exit prompt, and decline “Save day in progress?” to return to the main menu. | 8 (+8 window) | 62 s / 25 s |
| `saves-office` | F11 creates a tactical save. F12 loads the imported office save. Office Load resumes the new tactical save, then Alt-S updates its campaign quicksave. | 8 | 96 s / 15 s |
| `saves-continue` | Quickload the tactical save, load the imported office save with F12, quicksave in the office, then use the door and Continue Game to reopen the office. | 4 | 84 s / 13 s |
| `inventory-keys` | the combat save; I opens the tactical inventory and closes it again, F1..F8 switch mercs inside it, Escape | 9 (+9 window) | 51 s / 8 s |
| `campaign` | new game, A.I.M., hiring, Jack's briefing, island map, team and equipment screens (recorded by the Micky session) | 57 | 547 s / 59 s |
| `stash` | the combat save; the guard map (M) and the sector stash (I): an item from Jimmy's slot to the ground list and back, inspection, scroll / sort / merc controls, the opening and closing animations, the remote view of another sector, the GEAR button | 23 | 95 s / 12 s |
| `stash-inspect` | the combat save; the sector stash: short right-clicks on a ground row and on Jimmy's goggles slot open the native item description box, a left click closes each | 6 | 63 s / - |
| `swap` | the combat save; X on a merc next to the selected one (refused when not adjacent, two swaps with the walk animation and the turn-based AP debit) | 12 | 51 s / 8 s |
| `group-blocked` | the combat save with `JA_GROUP_TEST_TURNS=1` (selection band also in turn-based combat); a press on a tree under the X pointer, a drag over the squad (band drawn, squad selected), then a plain click on the tree (the game's own "no" click, identical to the build before) | 4 | 32 s / 9 s |
| `portrait-grow` | the combat save with `JA_PORTRAIT_GROW_TEST=3000`: the merc in slot 0 speaks, his face grows over his box two frames per step, Enter, it shrinks back (`portrait-grow.md`) | 11 (+11 window) | 27 s / 7 s |
| `show-through` | Show Through on (`JA_SHOW_THROUGH=1`); save `show-through-1` (the combat save with the seen enemy moved into a tree canopy): the enemy translucent in the tree in the window frames, zoomed out once at the end; the game's frames identical to the setting off (`show-through.md`) | 10 (+10 window) | 48 s / - |

## Running

```
pwsh source\tests\regress\run-scenario.ps1 -Scenario combat [-Exe <exe>] [-Out <folder>] [-Step 1600]
pwsh source\tests\regress\compare-runs.ps1 <folder A> <folder B>
pwsh source\tests\regress\contact-sheet.ps1 <folder>      (all frames in one sheet.png)
```

Defaults: `temp\out\ja-host.exe`, output in `temp\regress\<scenario>`. The run uses `game\data` (`JA_DATA_DIR`) and no `settings.json`, so the game's defaults; it is muted and hidden. `-Step 0` runs on the real clock (not repeatable). Several runs can go at once; each has its own write folder.

To check a change: build before it, run the scenarios into one folder each, build after it, run again, compare. A change that should not alter behaviour must give identical frames. Data files (`game\data`) must be the same for both runs.

## Separate checks

`test-slot-overwrite.ps1` runs saves against a locked slot (office and tactical: the old save stays, the game says that it could not save), recovery, and a save that carries the relation block. `test-relation-raises.ps1` and `test-micky-purchase.ps1` compile the production routines with clang and need no game: the raise a merc asks after his friend was let go and the block that keeps it; Micky's settlement and the keys of his sell question.

## The llasm build against the x86 build

The 64-bit llasm build (`building.md`) passes the same timer checkpoints as the x86 build, so the same scenario gives the same frames:

```
pwsh source\tests\regress\run-all.ps1 -Out temp\regress\x86
pwsh source\tests\regress\run-all.ps1 -Out temp\regress\llasm -Exe <full path>\temp\out-llasm\ja-llasm.exe -Baseline temp\regress\x86
```

Where two runs part, `JA_HOOK_TRACE=<file>` (every hook call and interrupt with the virtual time) shows the first event that comes at another virtual time; `JA_CHECKPOINT_LOG=<from ns>,<to ns>` then lists the checkpoints in that span (x86: the return address; llasm built with `build-llasm.ps1 -CheckpointIds`: the line of `temp\out-llasm\in\seg01_code.llinc`).

## Coverage of the converted patches

The hook counts show which converted code a scenario reaches. Not reached by any scenario (2026-11-29), so checked only by reading: group selection outside turns (all scenarios play turn-based combat; `group-blocked` reaches the band only through its test switch), the real-time half of real time until contact (no save of an enemy sector still in real time), throwing, several weapon special cases (chain saw cut, roof), most quirk and relation-voice lines, Micky's leaving and the sell key, item look while zoomed out. Tests with switches (`JA_MICKY_FORCE=1 JA_MICKY_SEED=7 JA_MICKY_WAIT=1500` for Micky's visit, `JA_PORTRAIT_OVERLAY=1` for floating portraits, `JA_TEST_HAND` for a mortar, launcher or chain saw in Jimmy's hand) were compared once by hand; a scenario file can now set them with `# env` (2026-11-30).

The sector stash and the merc swaps have their own scenarios (`stash`, `stash-inspect`, `swap`; every stash and swap hook is reached; not reached: the remote view's page arrows, the stash's held-item / no-room / pockets messages, Shift-taking a whole stack). Auto-bandage is reached only up to its per-frame check (`HookAbFrame`, `HookAbReset`, `HookAbLeave`): it needs the last enemy of a sector to die, and the combat save's sector 58 keeps its two enemies (soldiers 40 at tile (45,16) and 41 at (46,35), 75 and 60 hit points) through every scenario, so the prompt, the medics' jobs and the input cut-off (`HookAbSectorClear`, `HookAbInput` and all bridges) are checked only by reading. A save of a sector with one enemy left, or one just cleared with a bleeding merc and a medic with a kit, would reach them.
