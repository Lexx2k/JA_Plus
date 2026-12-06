# The speech portrait's grow and shrink

When a merc speaks on the tactical map, his small face grows over his portrait box into the large dialogue portrait, the text is shown beside it, and the face shrinks back. In JA Plus this looked slow and uneven. This file records why and what was changed (2026-12-01).

Marks: **C** confirmed (read in the listing and measured), **L** likely, **U** unverified.

## The routine

- **`loc_29544`: lays out a merc's speech (C).** Called from the field-line routine `loc_299B8` (after the line's text was fetched, `loc_24F08`), from `loc_297D4` and from four other places (`loc_50908`, `loc_5F539`, `loc_5F6D0`, `loc_5F878`). It copies the box background into a work area (`[loc_93E6C]+0x40`), and when the merc's portrait is to be drawn (`[esp+0x45] == 4`) loads it with `loc_320A0`. Then:
  - **Grow:** width from 28 (`esi = 0x1c`) and height from 26 (`[esp+0x14] = 0x1a`) by 7 and 6 per step until 56 x 50: **four steps**, each a call of `loc_29428`.
  - The speech itself: `loc_28034` (text, voice, mouth; it ends on Enter, Escape, Space, a click or its own time-out), a second `loc_28034` for a follow-up line.
  - **Shrink:** the same four sizes backwards (`loc_2976E`), again `loc_29428` per step, down to 28 x 26.
- **`loc_29428`: one step (C).** Pastes the saved background into the work area (`loc_52AE0`), scales the large face to the step's size into it (`loc_52B7C`, only above 28 wide), draws its white frame (`loc_46C44`), copies the work area into the frame `[loc_95678]` (`loc_52AE0`), and then calls **`loc_67250(30)`**.
- **`loc_67250(ms)`: a busy wait (C).** It counts to `ms x [loc_933C8]` in an empty loop. **`loc_67294`** sets `loc_933C8` once at start (from `loc_102C3`, before the intro): it times 2,000,000 passes of the same kind of loop with `loc_47040` (milliseconds of the DOS clock) and stores passes per millisecond. The game uses `loc_67250` at 24 places (30 ms here, also 1, 10, 20, 50, 90, 100, 150, 300, 800, 1000, 1500, 2000 ms elsewhere).

## Why it was slow and uneven

- **Every jump back and every call is a timer checkpoint (C).** SR's `ACTION_CONDITIONAL_JUMP_BACKWARD`, `ACTION_UNCONDITIONAL_SHORT_JUMP_BACKWARD` and `ACTION_CALL` are `call SR_CheckTimer` (`source\listing\macros.inc`), which runs `HostTickImpl` (`host.c`). Both the calibration loop and the wait loop have two per pass, so on the virtual clock (a fixed time per checkpoint) the wait is exactly 30 ms.
- **In real time the calibration does not match the tactical map (C).** At start `HostTickImpl` returns early (no window yet), so the 2,000,000 passes take 50 to 150 ms and `loc_933C8` came out as 13,333, 33,333 or 40,000 in four runs of the same exe. On the tactical map every checkpoint does more (timer poll, mouse, input replay, and every 16.7 ms a picture: zoom, portraits, Show Through), so a pass costs more and the "30 ms" lasted **59 to 223 ms**. One grow took **250 to 750 ms**, differing from start to start. The same holds for the game's other `loc_67250` delays (L: they are all longer than meant, by the same factor; not changed here).
- **The steps were shown unevenly (C).** The window gets a picture only at a checkpoint, every 16.7 ms (`host.c`, `next_frame`). A step is copied into the frame and then waits; whatever number of pictures fall into that wait is how long the step is seen. Measured per step (real clock): 4, 3, 3, 4 pictures; 9, 9, 9, 10; 11, 10, 10, 14. On the virtual clock, where 30 ms is close to two pictures, the grow fell on 2, 2, 2, 2 pictures and the shrink on 1, 2, 2, 2. The uneven counts in real time are the stutter.
- **Detailed portraits and zoom (C).** With `detailedPortraits` on, each picture costs more (the faces are drawn again in true colour), which makes the real-time wait somewhat longer still (172 against 143 ms per step in one pair of runs; the calibration's spread is larger than this). Zoomed out, the steps and their pictures are the same as at 1x: the portrait boxes are outside the map, and the frame shows them unscaled. Neither changes the cause.

## What JA Plus does

- **`HookPortraitGrowStep` (C)** replaces `mov eax, 0x1e / call loc_67250` at the end of `loc_29428` (`source\patches\patch-portrait-grow.ps1`, `source\host\host-portrait-grow.c`). It runs timer checkpoints, as the busy loop's jumps did (game timer, mouse, sound, pictures keep going), until **two more pictures** have gone to the window (`host_present_count`, counted in `host.c`). Each step is therefore on screen for exactly two frames, 33 ms, the game's 30 ms at the window's 60 pictures a second. A time limit (2 x 17 + 50 ms) ends the wait if the window shows nothing.
- Nothing else changes: the step sizes, the drawing, the speech, every other use of `loc_67250`.
- **Measured (C).** Real clock, `portrait-grow` scenario, two runs: grow 118 to 121 ms and shrink 127 to 130 ms (each step 2 pictures), with `detailedPortraits` on or off, against 250 to 750 ms before: at least twice as fast, and always the same. Virtual clock: every step 2 pictures, grow and shrink (before: 2, 2, 2, 2 and 1, 2, 2, 2). The captured window pictures show the four sizes 35, 42, 49, 56 one after the other and back, 1x and zoomed out.
- **Test aid and diagnosis.** `JA_PORTRAIT_GROW_TEST=<ms>[,<ms>...]`: the merc in slot 0 speaks a field line (`loc_299B8`, kind 0) that many milliseconds after the tactical map first took input (`HookPortraitGrowTest`, at `loc_13490` before `zoom_tick`; nothing happens without the switch). `JA_PORTRAIT_GROW_FRAMES=<n>`: pictures per step (0: the game's own busy wait, for comparing). `JA_PORTRAIT_GROW_LOG=1`: every step with real and virtual time, the picture count and `loc_933C8`.
- **Regression.** New scenario `portrait-grow` (the combat save, a speech at 3 s, Enter at 23 s, captures during grow and shrink). The other scenarios do not show the speech portrait and give frames identical to the build before.

## Since

- Done since: every other `loc_67250` delay now lasts its nominal time (`game-delays.md`, `HookGameDelay`). `JA_PORTRAIT_GROW_FRAMES=0` therefore waits a true 30 ms per step, not the old busy loop.
