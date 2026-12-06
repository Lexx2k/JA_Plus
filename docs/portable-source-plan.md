# Portable source: plan

Written 2026-11-29 as a starting point for a later session.

## Status (2026-11-30)

Work is on branch `claude/jagged-alliance-portable-conversion-51e586`.

- **Stage 0**: the build already ran from `source\` (`temp\out\`). Found on the way: with `core.autocrlf=true` a fresh clone got CRLF scripts and `patch-office-tooltip.ps1` failed; `.gitattributes` now checks the sources out with LF. The old folder `temp\sr-probe\windows-host` was not retired (it is in the main checkout, outside this branch).
- **Stage 1**: done, see `portable-stage1-findings.md`. The unpatched game runs as native x86-64 Windows both from SR's x64 output and from SR's llasm output (via `llasm.js`, a Node port of SR's D converter), to the main menu, the new-game screen and the tactical map from a save. The llasm IR compiles for aarch64 Linux and arm64 macOS. Material in `source\experiments\stage1\`.
- **Stage 2**: done for Windows, written but not compiled for Linux. `source\host\host-platform.h` with a Win32 backend (the old code; `build-host.cmd`, `game\japlus.exe` path unchanged) and an SDL3 backend (`source\CMakeLists.txt`, `build-and-probe.ps1 -Host sdl`); OS layers for Win32 and POSIX; the feature modules in portable C (`host-sys.c`, own PNG decoder `host-png.c`, identical to WIC on all of `game\data`; since 2026-11-30 the only PNG loader, the backends' WIC and SDL loaders are gone). Hidden-probe and visible-window captures match the previous build. How to build: `building.md`. Not done: any Linux compile or run (no Linux here), real mouse/keyboard checks by a person.
- **Stage 3**: first half done (2026-11-29, day): the patch logic is C. Every hand-written routine of the patch scripts is a hook function in the host (`HOST_HOOK Name` in the listing calls `void Name(HookRegs *r)`, `source\host\host-hook.h`); game routines are called back through `host_guest_call`. The scripts went from 57 files / 12,256 lines to 40 / 3,416; what is left in them is anchors, hook lines, the jumps after them, operand and table redirects, and labels or data other scripts anchor on. Checked with the virtual clock (`regression-tests.md`): six scenarios give byte-identical frames before and after every family. Coverage gaps are listed there; one behaviour change that no frame showed (the enemy launcher's loaded test) was found in review and undone. Second half (2026-11-29, afternoon): **the patched game runs as a native x86-64 Windows program from SR's llasm output with the full host, frame for frame like the x86 build.** `pwsh source\build\build-llasm.ps1` -> `temp\out-llasm\ja-llasm.exe` (how: `building.md`, "The portable (llasm) build").
  - *Patches*: written once, against the x86 listing. The build runs the unchanged x86 listing pipeline on a staged copy, and `source\llasm\port-patches.js` carries the difference before/after the patches over to SR's llasm listing (matching every x86 line to its llasm group through SR's comment lines; added lines translated by `source\llasm\x86.js`, with NASM macros/defines/local labels; a flag analysis translates original lines whose SR form no longer fits; data edits, a patches' data segment, exports, cdecl wrappers for C functions the listing calls, relocations for C addresses in data). A round trip without patches reproduces SR's llasm exactly. So no patch script needed a second set of anchors; a new patch only has to stay within the translator's instruction subset (it says which line it cannot take).
  - *Host*: the same C files built as 64-bit (`/DJA_LLASM`); `host-llasm.c` replaces `startup.asm` (CPU block glue, hooks, `host_guest_call`, timer/sound thunks, interrupts, tile-program interpreter, also for programs a hook calls). Game addresses stay host addresses (image fixed below 2 GB). 64-bit fixes: `guest_zoom_vars` and three game pointer variables (Micky, weapons) read as 32-bit game addresses; `HostOsRunGame` runs the game on a second thread on Win64 (the first thread's stack covers 0xA0000). The timer checkpoint from C is `host_guest_checkpoint` in both builds (the two listing stubs are gone).
  - *Same checkpoints*: frames can only match if both builds pass the same timer checkpoints. SR places the ACTION_ macros at the same instructions in both outputs; three differences had to be removed: the llasm profile's replacements of the palette loops and the tile call had dropped the x86 listing's checkpoints (restored), code SR translates only through `fixup_interpret_as_code.sci` runs natively (without checkpoints) in the x86 build (checkpoints left out there, 333 groups), and the game's memset aligns to 32 bytes, so the llasm data segments are 4096-aligned like the x86 sections. The game's stack below esp is written as the x86 build's thunks write it.
  - *Checked*: the regression scenarios (now nine, 336 frames, virtual clock) are byte-identical between `ja-llasm.exe` and the x86 exe of the same commit, the hook counts are equal, and `JA_HOOK_TRACE` (every hook call and interrupt with the virtual time) is identical for the first two million events of `combat`. The x86 build stays byte-identical to `temp\regress\base`. The IR also compiles for `aarch64-linux-gnu` and `arm64-apple-macos11` (not linked, not run; macOS needs the `-ptrofs` mode of stage 1 and a POSIX host).
  - *SDL backend, 64-bit* (2026-11-30): `build-llasm.ps1 -Backend sdl` -> `ja-llasm-sdl.exe`, with SDL3 built as 64-bit from `source\third_party\SDL`; the nine scenarios give the same frames as the Win32 backend. So everything a Linux or macOS 64-bit build needs is in place except the compile and link there.
  - *Speed* (2026-11-30, measured with the sampling profiler `JA_PROFILE` and `source\llasm\tools\profile-report.js`): two thirds of the zoomed map's time went to two things. The game's keyed sprite copy (`loc_52425`) crossed several of llasm's per-label functions for every pixel; it is now C (`thunk_ja_blit_keyed`, listed in `source\llasm\host-routines.txt` so that the patches' changes there are not carried over). The tile programs were decoded on every call; they are now decoded once and kept with a copy of their bytes. zoom: 135 s -> 51 s, against about 39 s for the x86 build on the same machine; combat-fight: 108 s -> 38 s, the x86 build 41 s (one run at a time; a busy machine slows both alike). The cpu block is also `noalias` in the IR (about 1 %).
  - *Not done*: Linux/macOS hosts for the 64-bit build; `ptrofs` mode with the full host. `patch-autobandage*`, `patch-swap-mercs` and `patch-sector-stash` go through the translator as they are, including their direct C calls. Code where an indirect call in the game itself lands in data (tile programs) is only handled at `loc_52DD8` and in `host_guest_call`.
  - *Runs that parted "under load"* (until 2026-11-30): not load, but the desktop's keyboard. The Win32 backend read the left Ctrl key of the whole desktop (`GetAsyncKeyState`) and the lock keys, so a Ctrl press in another program during a test turned a scripted click into a Ctrl-click. Both backends now read the keyboard only while their window has the focus (`regression-tests.md`).
- **Stage 4**: not started.

**In `main`.** The conversion branch was merged into `main` on 2026-11-29 (`fb145e4`, pushed) and is kept in step with it; `game\japlus.exe` is the Win32 x86 build of it. New host code: no Windows calls outside `host-platform-*win32.c` (use `host-sys.h`, `host-png.h`, `host-platform.h`); draw by returning pixels for `HostComposePicture`, as `host-zoom.c` and `host-portrait-overlay.c` do; add a new host `.c` file to `build-host.cmd` and `CMakeLists.txt`. `sh source/tests/portable/syntax-check.sh` checks the modules. New patches: logic in C behind a `HOST_HOOK`; a patch that changes a routine listed in `source\llasm\host-routines.txt` needs the C version in `host-llasm.c` changed the same way.

Open questions 1–4 below were not answered by the user; the work followed the suggested answers (Linux first, SDL3, tools documented as requirements).

## Goal

The project becomes source that other people can build for their own system (Windows, Linux, macOS, x86 or ARM), given their own copy of the original game. Not a single program file that runs everywhere (that does not exist in practice), and not a browser version (the user does not need one).

Today the game is one Windows program, `game\japlus.exe`. It consists of:

- **The original game code**, turned from the DOS program `JA.EXE` (English GOG version 1.13) into an x86 assembly listing by the static recompiler SR (`source\third_party\SR`). The listing is regenerated on every full build and is not in the repository.
- **Our engine patches**: 48 PowerShell scripts in `source\patches`, about 11,000 lines. Each replaces exact text snippets in the listing with new x86 assembly.
- **Our host**: about 10,600 lines of C in `source\host`. It provides what DOS provided (files, timer, keyboard, mouse, video memory, sound) and holds most of the added features' logic and data loading. The window, drawing, sound output, input and start-up parts call Windows directly.

## What already fits the goal

- The repository holds no game code. A build needs the builder's own `JA.EXE`; the listing is produced from it. A regeneration from `JA.EXE` plus all patch scripts was shown to be byte-identical to the listing in use (see `docs\source-layout-plan.md`), so there are no hand edits hidden in generated files.
- SR's own README lists Windows (x86/x64), Linux (x86/x64/arm/arm64/riscv64) and macOS (x64/arm64) as targets. Besides x86 assembly it can emit a portable form called **llasm**, and it ships a program (`source\third_party\SR\llasm`) that converts llasm to LLVM's intermediate representation, which compiles to native code for any of those systems. This was read in the README on 2026-11-29; it has not been tried on this game.
- NASM and PowerShell 7 run on all three systems. The music library (libADLMIDI) is portable C++.

## What is missing

1. **The tracked source is not yet the real build.** The game is still built in the ignored folder `temp\sr-probe\windows-host`; `source\` is a copy that every new feature is installed into as well. The cut-over (phases Repoint and Retire of the move script) is not done, and the new layout has not been built on the real project. See `docs\source-layout-plan.md`.
2. **The host is Windows-only** in its window, drawing (GDI), sound output (winmm), input, PNG loading (WIC), folder dialog, message boxes, console, process supervision and start-up code. Files involved most: `host.c`, `host-audio.c`, `host-launch.c`, `host-menu.c`, `host-zoom.c`, `host-mods-pictures.c`, `host-mods-window.c`, `host-timer.c`. The feature modules (`host-mods-*.c`) mostly use plain C plus file access and should carry over with small changes.
3. **The patches are x86 assembly.** As long as they are, the game can only be built for x86 systems. They use registers and processor flags directly and jump to original labels (`loc_XXXXX`).
4. **The build is tied to this PC**: Visual Studio's compiler through `build-host.cmd`, fixed paths, a 32-bit Windows link line with a fixed base address and a writable code section.
5. **The game code assumes fixed low addresses** (video memory at 0xA0000, the low-memory area, 32-bit pointers kept in game data). The host maps real memory at those addresses today, which is the source of the "could not map video memory" start failure. A 64-bit or ARM build needs SR's way of handling this (its 64-bit loader, `source\third_party\SR\SR64-loader`, exists for that purpose; how it applies here is not yet looked at).

## Stages

Each stage ends in something that runs and can be compared with the current Windows build.

### Stage 0: finish the source move
Make `source\` the build that produces `game\japlus.exe`; retire the old folder. Needs everything idle and the other coding session told the new paths. Small.

### Stage 1: feasibility check of the portable route
Build the **unpatched** game through SR's llasm output and the llasm converter for native Windows, linked with a minimal copy of the current host, and see it reach the main menu. Questions it must answer:

- Does SR produce a complete llasm listing for this game with the existing profile (`source\listing\*.sci`)?
- What does the generated form look like, and how would a patch be written against it: as text replacement in the llasm listing (same method as today), or as C functions called from hooks?
- How are the fixed addresses and 32-bit pointers handled in a 64-bit build?
- How fast is it compared with the x86 build? (The map is redrawn thousands of times a second by the zoom patches.)

Small, and it decides whether stages 3 and 4 are realistic. Do this before anything is rewritten.

### Stage 2: portable host
Replace the Windows-only parts with a cross-platform library (SDL is the obvious candidate: window, 2D drawing, audio, input, message boxes; PNG loading through a small portable decoder). Keep the x86 listing and all patches unchanged. Result: the same game built for Windows and for Linux on x86 PCs from one source, plus a cross-platform build description (CMake) and a "how to build" document. Medium. Not wasted if stage 3 follows, because the portable host is needed there too.

Points to settle in this stage:
- Where the 320x200 frame, the zoom composition and the tracer are drawn (a streaming texture replaces the GDI calls).
- The hidden test mode and the probe captures must keep working, since every test in this project relies on them (`JA_HIDE_DISPLAY`, `JA_PROBE_EVENTS`, capture modes).
- Start-up: game folder from `settings.json`, disc image extraction, `debug.log`; the self-copy retry for the address clash is Windows-specific and may not be needed elsewhere.

### Stage 3: game code and patches in portable form
Switch the listing to llasm and port the patch scripts one by one, in build order, comparing behaviour with the x86 build after each (same save, same scripted input, same captures). Large: this is the 11,000 lines. Patches that only place a call into the host are quick; patches with hand-written routines (enemy AI, crouched firing, zoom scaling, bullets, real time until contact, Micky) are the bulk. Where a hand-written routine is long, moving its logic into C and leaving only a hook in the listing makes it portable and easier to maintain.

A lesson to carry over: a test aid in the bullet patch changed processor flags before saving them, which made bullets invisible whenever its log was off, and every test had run with the log on. After porting a patch, test it with its diagnosis switched off as well.

### Stage 4: other systems
Builds for macOS and for ARM, by people who have those systems. Mostly build work and testing once stages 2 and 3 are done.

## Until this starts

- Every patch added from now on is one more to port in stage 3. Prefer putting new logic into C with a small hook in the listing over long assembly routines.
- New host code should avoid Windows-specific calls where that is easy (plain C file access, no new GDI or window code outside the files listed above).
- A cheap side experiment that needs no work here: try the current `japlus.exe` under Wine on Linux and CrossOver on a Mac. If that runs well, it covers private use on those systems without any port.

## Size, roughly

| Stage | Size |
|---|---|
| 0 Source move | small |
| 1 Feasibility check | small |
| 2 Portable host | medium |
| 3 Patches in portable form | large, about as much as the engine patching done so far |
| 4 Other systems | small to medium, needs testers |

## Open questions for the user

1. Is Linux on ordinary PCs enough for a first result (stage 2), with Mac and ARM later (stage 3)? Suggested: yes.
2. May new features slow down while stage 3 runs, or should porting happen alongside new work? Suggested: freeze new engine patches during stage 3, or accept that each new one is written twice.
3. SDL as the host library? Suggested: yes.
4. Should the build fetch NASM and LLVM itself, or document them as requirements? Suggested: document them.
