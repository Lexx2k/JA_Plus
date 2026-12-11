# The game's delays (`loc_67250`)

JA1 waits with one routine wherever an animation or a message is to stay on screen for a while. In JA Plus every one of these waits lasted several times longer than the game meant, and by a factor that changed from start to start. This file records why, every place that waits, and what was changed (2026-12-01). The speech portrait's own wait had already been replaced before (`portrait-grow.md`).

Marks: **C** confirmed (read in the listing and measured or seen in a run), **L** likely (read in the listing, not seen), **U** unverified.

## The routine and its calibration

- **`loc_67250(eax = ms)` (C)** counts to `ms x [loc_933C8]` in an empty loop and returns; it keeps every register but `eax`.
- **`loc_67294` (C)**, called once from `loc_102C3` at start (before the intro, before any window exists), counts 2,000,000 passes of the same kind of loop between two reads of the DOS clock (`loc_47020` / `loc_47040`, milliseconds) and stores passes per millisecond in `loc_933C8`. If the clock reads 0 it leaves `loc_933C8` at 0 (every delay then returns at once).
- On DOS the calibration and the waits ran the same code at the same speed, so a delay lasted its nominal time.

## Why the delays were too long in JA Plus

- **Every jump back and every call is a timer checkpoint (C).** SR turns them into `call SR_CheckTimer` (`source\listing\macros.inc`), which runs `HostTickImpl` (`host.c`). Both loops have two per pass.
- **A checkpoint costs little at start and much on the map (C).** At start `HostTickImpl` returns early (no window). Later every checkpoint polls the host timers, the mouse and the input replay, and every 16.7 ms one of them composes and presents a picture (zoom, portraits, Show Through). So a pass of the wait loop takes several times longer than a pass of the calibration: measured `loc_933C8` 13,333 .. 40,000 in four starts of the same exe, a 30 ms wait 59 .. 223 ms on the tactical map (`portrait-grow.md`).
- **On the virtual clock the delays were exact (C).** With `JA_VIRTUAL_CLOCK` every checkpoint is the same fixed time, at start and on the map, so `ms x [loc_933C8]` passes are `ms` milliseconds (`loc_933C8` = 312 at 1600 ns per checkpoint: 4,000,000 checkpoints are 6.4 s).

## Every caller

24 calls in the original listing; one (the speech portrait) is already replaced by `HookPortraitGrowStep`. "Esc" means the loop also ends when Escape is pressed (`loc_67300`).

| Routine | ms | What waits | Mark |
|---|---|---|---|
| `loc_124FC` | 1 | curtain closing over the map frame: one column pair per step (`patch-zoom.ps1` scales it) | C |
| `loc_1259C` | 1 | curtain opening: one row per step | C |
| `loc_1ABAC` | 50 | after a sound (`loc_5CB34`, 0x2B11) when no voice line is played instead (`loc_1163BD` = 0) | L |
| `loc_1ABAC` | 100 | after a merc's battle sound and the "BAD" message (`loc_3F724`, `loc_24E44`, `loc_5C9C0`) | L |
| `loc_29428` | 30 | speech portrait grow / shrink step (replaced earlier: `HookPortraitGrowStep`, 2 frames) | C |
| `loc_332E4` | 20 | portrait box animation, 3 or 4 steps (`loc_32E74` + `loc_33204`, portrait to the screen) | L |
| `loc_3A4A4` | 10 | a merc dies: per step of the death morph of his portrait (`dat\mf1.dat`, `morf%d.pcc`) | L |
| `loc_3CFD0` | 1000 | after a merc's battle sound and the "GOOD" message | L |
| `loc_45624` | 800 | a message box stays up before it is taken down (only for one kind of box) | L |
| `loc_4FB94` | 2000 | day flow, before the next screen (`loc_5F2F8`, `loc_62EB4`) | L |
| `loc_513E4` callers (`loc_51470`) | 30 | the cash counter counts down in steps (`loc_229FC4`) | L |
| `loc_53A9C` | 1000 | tactical inventory, when the item on the pointer (`loc_222B50`) is 0x4F | L |
| `loc_63254` | 1000 | after a merc's battle sound and the "GOOD" message | L |
| `loc_6416C` | 90 | dialogue / button composition: a 32 x 24 picture copied to the frame, then the wait | L |
| `loc_6494C` | 30 | per step of a sliding picture (32 x 24) | L |
| `loc_64D20` | 150 | per step while `loc_963BC` is set | L |
| `loc_65FB0` | 15 x up to 30 / 60, 30 x 10 | the morph sequence (`dat\mf1.dat`, `dat\mf2.dat`, `morf%d.pcc`), Esc | L |
| `loc_6630C` | 20 | zooming copy of the canvas, 10 steps | L |
| `loc_66604` | edi x up to 260 | the Sir-Tech logo / title (`sirtech.flc`, `FX\TITLE`, `dat\title.dat`), Esc | L |
| `loc_6D1A8` | 1500 + 300 | enemy turn: before and after `loc_5F4C4` (a speaker's line) | L |

Decision per caller: **all of them get their nominal time.** Every wait was meant as milliseconds of real time (that is what the calibration is for), none depends on taking longer, and none counts on the wait being short either: the long ones (800 .. 2000 ms) are pauses for reading a message or hearing a sound, the short ones (1 .. 150 ms) are animation steps. In JA Plus the long ones lasted 2 to 7 s, the AI's pause up to 12 s.

## What JA Plus does

- **`HookGameDelay` (`source\host\host-delay.c`, `source\patches\patch-delay.ps1`)** replaces the body of `loc_67250`. It runs timer checkpoints, as the loop's jumps did, so the game timer, sound, mouse and pictures keep going during the wait, until `ms` milliseconds of the host's high-resolution counter have passed. A wait of 0 or less returns at once, as the loop did.
- **Animation steps are paced, not just waited (C).** An animation calls the delay once per step from the same place, after drawing the step. A wait from the same return address that follows the last one within 100 ms continues its schedule: step k ends k x ms after the first step began, so the drawing time is not added on top (on DOS drawing a curtain column cost next to nothing; here the close curtain's two column fills run about 1,000 checkpoints per step). A sequence more than 50 ms behind its schedule starts again from now; a wait from another place, or after a pause, starts from now.
- **The processor rests during a wait.** While more than 2 ms remain, the host sleeps 1 ms between two checkpoints (`JA_IDLE_SLEEP=0` turns this and the next item off).
- **Loops that wait for input rest too.** `HookInputPoll` (`patch-idle-poll.ps1`) stands at the start of the input poll `loc_678E8`. When the same place polls again within a millisecond, the loop had nothing to do, and the host sleeps 1 ms, then runs eight checkpoints so that a click that came in meanwhile is in the game's queue before the poll reads it. `loc_67C54` and `loc_67C68` wait for a released button and drop what they read, and the tactical loop calls both in every pass: there the host rests only while the button is down. Without these two rules up to 40% of the clicks on the map were lost. `JA_IDLE_STATS=1` logs polls and rests per caller.
- **On the virtual clock** nothing sleeps, and the delay routine runs exactly the old loop's number of checkpoints, `2 x ms x [loc_933C8]`, which was already the nominal time there, so the regression runs stay identical to the builds before.
- The calibration `loc_67294` is unchanged (it still runs at start; on the real clock nothing reads its result any more).
- `JA_GAME_DELAY=0`: the old loop's count on the real clock too (to compare). `JA_GAME_DELAY_LOG=1`: every delay with its nominal and its real length and the return address (`temp\out\ja-host.map` names the routine).
- `JA_PORTRAIT_GROW_FRAMES=0` (the speech portrait's diagnosis switch) now waits through this hook, so it gives the nominal 30 ms, not the old loop.

## Measured (C)

Real clock (`run-scenario.ps1 -Step 0`, `JA_GAME_DELAY_LOG=1`), the new wait against the old loop count (`JA_GAME_DELAY=0`, same exe), span from the first step's start to the last wait's end:

| Sequence | Nominal | Old | New |
|---|---|---|---|
| close curtain `loc_124FC`, 112 steps of 1 ms (`combat-turns`, `combat-fight`) | 112 ms | 248 .. 607 ms | 112.0 ms |
| open curtain `loc_1259C`, 84 steps of 1 ms | 84 ms | 176 .. 470 ms | 84.0 ms |
| Sir-Tech title `loc_66604`, steps of 5 ms (Escape ends it) | 5 ms per step | 8.1 .. 20 ms per step | 5.0 .. 5.1 ms per step |
| speech portrait with `JA_PORTRAIT_GROW_FRAMES=0`, 4 steps of 30 ms | 120 ms | 645 ms | 120.0 ms |

The other callers are not reached by any scenario (no merc dies, no AI pause, no office day change, no cash counter in them), so they are checked by reading only; they go through the same hook.

The first measurements showed the curtains still at about 4.5 ms per step with the new wait: that was the log itself (one unbuffered `fprintf` to `stderr` per step). The log now collects its lines in memory and writes them after a pause.

Virtual clock (`run-all.ps1`, before and after, 18 scenarios): every frame identical except the scenarios that differ from run to run anyway (`options-quit`, `options-screen`, `saves-continue`, `saves-office`, `saves-options`, `zoom` frames 19 / 518 / 519, `regression-tests.md`).

## Not done

- The llasm build was not built or run with the hook (it uses the same patch and `host_guest_checkpoint` of `host-llasm.c`) (U).
- The calibration still runs at start (about 50 .. 150 ms); skipping it on the real clock would save that time but was left alone.
