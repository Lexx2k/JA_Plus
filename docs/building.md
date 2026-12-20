# Building the game

## Quick start on x64 Windows

Use a Git clone, PowerShell 7.2 or newer (`pwsh`), Git for Windows and the English GOG 1.13 installation. The setup script uses the Windows copies of `curl.exe` and `tar.exe`. No Visual Studio, CMake or administrator access is needed for this build.

From the repository folder, run

```powershell
pwsh -NoProfile -File source/build/build-portable-win32.ps1 -Probe
```

The script checks `JA_EXE`, then `JA_INSTALL`, the game's `gameFolder` in `game/settings.json`, and the folders `GOG Games\Jagged Alliance` and `Games\Jagged Alliance` on fixed drives. To choose another installation, supply the executable explicitly.

```powershell
pwsh -NoProfile -File source/build/build-portable-win32.ps1 -GameExe 'D:\My Games\Jagged Alliance\JA.EXE' -Probe
```

1. The build calls `source/build/setup-build.ps1`. It initializes SR and libADLMIDI at the revisions recorded by Git, downloads LLVM-MinGW and NASM, and verifies both archives against pinned SHA-256 hashes before extraction. The first run needs internet access. You can also run setup on its own. Tools and archives stay under `temp/native-tools/`.
2. The compiler builds SR and the 32-bit Win32 host. The build uses the same patch scripts and assembly cache as the Visual Studio build, and links against the repository's `game/ADLMIDI.dll`. Add `-Full` to regenerate the patched listing and assembly even on a cache hit.
3. The executable and its DLL go to `temp/out/portable/`. The optional `-Probe` starts the game hidden and muted, captures a frame and checks for a clean exit. It needs the installed `JA1.gog` disc image or an extracted disc in `JA_CD_ROOT`. Look under `temp/out/portable/probe/` for `startup.log` and `test.bmp`.

The build leaves `game/japlus.exe` and your saves alone. To play the new build with the repository's data, copy `temp/out/portable/ja-host.exe` to `game/japlus-local.exe` and launch that copy. The `stage.ps1` command below is for the Visual Studio build.

The game is the original `JA.EXE` (English GOG version 1.13), translated into a 32-bit x86 listing by the static recompiler SR, changed by the patch scripts in `source\patches`, assembled with NASM and linked with the host in `source\host`. The repository holds no game code: every build needs your own copy of `JA.EXE`, and the game needs your installed game (`JA1.gog` disc image) to run.

## Repository layout (since 2026-11-29)

```
docs\        documentation
editor\      the data editor
game\        the playable folder: japlus.exe, data\, settings
source\      everything the build needs
  build\       build scripts (build-and-probe.ps1, build-host.cmd, stage.ps1, ...)
  host\        the C host
  listing\     SR profile and listing support files
  patches\     the engine patch scripts
  CMakeLists.txt, cmake\   the CMake build (SDL host)
  tests\  experiments\  resources\  tools\
  third_party\ SR and libADLMIDI (submodules), nasm\ and SDL\ (ignored, unpacked by hand)
temp\        ignored: build output (temp\out\), the extracted disc (temp\disc\), test runs
```

There are two hosts, built from the same C sources and differing only in the window-system backend (see `source\host\host-platform.h`):

| Host | Backend | Built by | Systems |
|---|---|---|---|
| Win32 (reference) | `host-platform-win32.c`: Win32 window, GDI, winmm | `source\build\build-host.cmd` (Visual Studio) | Windows |
| SDL | `host-platform-sdl.c`: SDL3 | `source\CMakeLists.txt`; `build-llasm.ps1 -Backend sdl` (64-bit) | Windows, Linux (x86, 32-bit); Windows x64 (llasm) |

The shared host C files are listed in `source/build/host-sources.txt`. Each build adds its platform and architecture files.

Both use the same operating-system layer (`host-platform-os-win32.c` on Windows, `host-platform-os-posix.c` on Linux) and produce the same picture, input and sound behaviour. The staged `game\japlus.exe` is still the Win32 host.

## Local build files and scratch cleanup

| Path | What it holds | How to recover it |
| --- | --- | --- |
| `temp/disc/` | Extracted English GOG JA1 disc, used by the editor and native build probes. The editor uses `DAT/INV.DAT` for item pictures. | Extract `JA1.gog` from the installed game, keeping its directory layout. The editor also accepts `JA_CD_ROOT` or `--disc` when you already have an extracted copy. |
| `temp/out/` and `temp/out-llasm/` | The current build, generated listings, object cache, and locally built dependencies. The regular Windows build and staging commands use `temp/out/`. | Use the Windows build instructions below. Rebuild the local SR and libADLMIDI tools if their outputs were removed. |
| `temp/runtime-saves/` | Legacy saves and the default overlay for the command-line editor extractor. | Keep these if they are the only copy of a save. Current play uses the launcher’s separate save location. |
| `temp/release/JAPlus-Windows.zip` | Locally generated Windows release package. | Re-run `source/build/package-release.ps1` for the currently staged build. |
| `temp/regress/` and individual QA folders | Test binaries, screenshots, logs and per-run write directories. A single write directory can contain a full generated game-data copy. | See [Regression tests](regression-tests.md) for the runner, scenario inputs and save fixtures. Keep any custom replay input or source save you still need. |

The game installation has its own `temp/` folder for local experiments. Keep durable findings and reproducible steps in `docs/`. Keep reusable scenario inputs with `source/tests/` when they can be checked in. During cleanup, check for uncommitted changes and submodules in old Git worktrees and verify their features are in the current build before removing them with `git worktree remove`. Prefer the shared disc extraction to a copy in each QA directory.

The standalone Windows regression scripts also create working folders under `%TEMP%`, including `ja-replay-*`, `ja-hostile-exit-*`, `ja-save-delete-*`, `ja-slot-overwrite-*`, `ja-campaign-library-*` and `ja-quick-rotation-*`. Completed runs can be removed once their logs are no longer needed. The scripts recreate their fixtures and working files from the repository.

The QA archives under `temp/archived-*.zip` store identical files once. To retrieve a file, find its original path in `paths.json`, extract `files/<hash>`, and rename it to the original filename. Archives covering both temp folders also record whether that path was relative to the installation or repository temp folder. The launcher can regenerate its own disc cache from the installed disc image.

## Requirements for the manual builds

- **Your `JA.EXE`** (English GOG 1.13, SHA-256 starting `93C51FF7`). Set `JA_EXE=<path>` or `-DJA_EXE=<path>`; the default is `D:\Games\Jagged Alliance\JA.EXE`.
- **The submodules**: `git submodule update --init` (`source\third_party\SR`, `source\third_party\libADLMIDI`).
- **NASM** 2.15 or later. Windows: unpack it into `source\third_party\nasm\` (ignored by git), or have it on `PATH`. Linux: the `nasm` package.
- **PowerShell 7** (`pwsh`): the patch scripts are PowerShell. Linux: the `powershell` package from Microsoft.
- **CMake** 3.21 or later and a **C/C++ compiler**: Visual Studio 2022 or later with the x86 tools on Windows; gcc or clang with 32-bit (multilib) support on Linux.
- **SDL 3.4 or later** for the SDL host, as a 32-bit x86 build (`find_package(SDL3)`; give its location with `-DSDL3_DIR=<prefix>/lib/cmake/SDL3` or `<prefix>\cmake`). It is not part of the repository.
- libADLMIDI is built from the submodule by both builds (shared library, the emulators DOSBox, ESFMu, Java, MAME and Opal switched off).

## Windows

### The Win32 host (as before)

```
source\build\build-sr.cmd                     (once: SR into temp\out\sr\SR.exe)
source\build\build-adlmidi.cmd                (once: libADLMIDI into temp\out\adlmidi\Release)
pwsh source\build\build-and-probe.ps1         (listing, patches, NASM, link -> temp\out\ja-host.exe, hidden probe)
pwsh source\build\build-and-probe.ps1 -NoProbe
pwsh source\build\build-and-probe.ps1 -Full   (rebuild the listing and ja.obj even when the cache says they are unchanged)
pwsh source\build\stage.ps1                   (copies temp\out\ja-host.exe to game\japlus.exe)
```

#### Windows release package

Set `JA_RELEASE_VERSION` in `source/host/host.c` to the release version (1.0, then 1.1, 1.2 and so on) before building. The window title and in-game version notice append a build number that advances with the Git commit count. Build 335 corresponds to commit count 8 in the rewritten history.

Run `pwsh source/build/package-release.ps1` to create `temp/release/JAPlus-Windows.zip` from the staged Windows executable, its DLL, tracked game data, fresh settings and the repository README. Extract the ZIP and run `japlus.exe`. The launcher needs an English GOG Jagged Alliance 1.13 installation.

On GitHub, run **Actions → Draft Windows release → Run workflow**, select the branch and enter a release tag. The workflow packages the files checked into that branch at the selected commit and attaches the ZIP to an unpublished release draft. Check in any new staged executable or DLL before running it.

#### Build times and the ja.obj cache

A full build (SR, patches, NASM, host) takes about one minute: SR about 1 s, the patch scripts about 40 s, NASM about 5 s, the host about 5 s. A build where only host C files changed takes about 5 seconds, because `build-and-probe.ps1` keeps `temp\out\ja.obj` between builds:

- `temp\out\ja.obj.key` holds a SHA-256 of everything SR, the patches and NASM read: `JA.EXE` (`JA_EXE`), `SR.exe`, `nasm.exe`, every file in `source\patches`, `source\listing` and SR's `x86-support`, the script's own steps between `#region cached-steps` and `#endregion cached-steps` (including the NASM flags), `export-guest-labels.ps1`, `pack-data-lines.ps1`, and the `GUEST_LABEL(...)` names in `source\host\*.c`.
- When the key matches and `ja.obj` exists, SR, the patches and NASM are skipped ("Listing inputs unchanged: reusing temp\out\ja.obj") and only the host is compiled and linked. Otherwise the key is deleted, the listing and `ja.obj` are rebuilt, and the new key is written after NASM succeeds.
- Adding or removing a `GUEST_LABEL` in a host C file changes the key (the labels are exported from `ja.asm`), so that build is a full one.
- `-Full` ignores the key and rebuilds. Use it when something outside the list changed, for example a different NASM include found on the system.
- Only the Win32 host uses the cache. `-ListingOnly` (CMake, `build-llasm.ps1`), `-PrePatch` and `-Host sdl` always make the listing. `-ListingOnly` does not touch `ja.obj` or its key.
- The cache keeps one entry. Switching back and forth between two patch versions rebuilds each time.
- The patched listing in `temp\out` is not refreshed on a cached build. Run with `-Full` or `-ListingOnly` when you need it.

Before NASM, `pack-data-lines.ps1` merges runs of single-byte `db N` lines in `seg01.inc` and `seg02.inc` into lines of up to 64 values (2.8 million lines become about 0.2 million). The bytes stay the same, and a run never crosses a label or any other line. This halves NASM's time (about 9 s to about 5 s). `-ListingOnly` stops before this step, so CMake's and llasm's listing is unpacked. A full build used to take about 6 minutes. Most of that time (about 4.5 minutes) went to `export-guest-labels.ps1`, which ran one regex over the 20 MB listing per label; it now reads the listing once.

### The SDL host

Either through the same script, which makes the listing and then runs CMake (`temp\out\cmake-sdl`), using `temp\out\sdl3-x86` as SDL3 when it is there:

```
pwsh source\build\build-and-probe.ps1 -Host sdl [-NoProbe]      -> temp\out\cmake-sdl\Release\ja-host.exe
```

or with CMake alone, which also builds SR and makes the listing itself (it runs `build-and-probe.ps1 -ListingOnly`):

```
cmake -S source -B temp\out\cmake-sdl -A Win32 -DSDL3_DIR=<SDL3 for x86>\cmake [-DJA_EXE=<path to JA.EXE>]
cmake --build temp\out\cmake-sdl --config Release
```

The program, `SDL3.dll` and `ADLMIDI.dll` end up in `temp\out\cmake-sdl\Release\`. Options: `-DJA_SR_EXECUTABLE=<SR.exe>` uses an existing SR; `-DJA_LISTING_EXTERNAL=ON` takes the listing already in `temp\out\` as it is; `-DJA_ADLMIDI_DIR=<folder>` links an existing libADLMIDI.

The patch scripts read and write the listing in `<repository>\temp\out\` (the path is fixed in every script), so one listing serves both hosts. A listing made by the CMake-built (32-bit) SR was byte-identical to the one made by `temp\out\sr\SR.exe`.

### The portable (llasm) build: native 64-bit Windows

Stage 3 of `portable-source-plan.md`. The same game, patches and host, but the game code comes from SR's portable **llasm** output instead of its x86 listing, is turned into LLVM IR by `source\llasm\llasm.js` (a Node port of SR's D converter) and compiled by clang; the host is built as 64-bit. Output in `temp\out-llasm\` only (`temp\out\` is not touched).

```
pwsh source\build\build-llasm.ps1 [-NoProbe]          -> temp\out-llasm\ja-llasm.exe (+ ADLMIDI.dll, 64-bit)
pwsh source\build\build-llasm.ps1 -Unpatched          the game as SR translates it (no patches; stubs for what the host expects of them)
pwsh source\build\build-llasm.ps1 -ReuseX86           keep the staged x86 listing of the last run (saves about a minute)
pwsh source\build\build-llasm.ps1 -Target aarch64-linux-gnu   compile the IR for another system and stop (no host, no link)
pwsh source\build\build-llasm.ps1 -Backend sdl       the SDL3 host instead of the Win32 one -> temp\out-llasm\ja-llasm-sdl.exe (+ SDL3.dll)
pwsh source\build\build-llasm.ps1 -HostOnly          only the host and the link, with the game code of the last run (host changes, the other backend)
```

Requirements on top of the x86 build: **Node.js** (18 or later), **clang** (LLVM 17 or later; 22.1 used), Visual Studio's **x64** tools, CMake (libADLMIDI as a 64-bit DLL, built on the first run into `temp\out-llasm\adlmidi`; for `-Backend sdl` SDL3 as a 64-bit DLL from `source\third_party\SDL`, built on its first run into `temp\out-llasm\sdl3-x64`). SR is built twice from the submodule on the first run: with `OUTPUT_TYPE OUT_LLASM` (`temp\out-llasm\sr`) and as usual (`temp\out-llasm\sr-x86`).

The steps:

1. SR (llasm) translates `JA.EXE` with the llasm profile `source\llasm\profile` (0 errors). The llasm includes are in `source\llasm\inc` (`ja-host.llinc`: the procedures the host provides; `macros.llinc`: SR's ACTION_ macros and `HOST_HOOK`).
2. The patches: the patch scripts are written once, against the x86 listing. The script runs the x86 listing pipeline (`build-and-probe.ps1 -ListingOnly -PrePatch`) on a staged copy of `source\` in `temp\out-llasm\stage`, and `source\llasm\port-patches.js` carries the difference between the x86 listing before and after the patches over to the llasm listing (how: the comment at the top of that file; report in `temp\out-llasm\port-patches.txt`). `HOST_HOOK Name` becomes a call of a generated wrapper around `void Name(HookRegs *)`.
3. `llasm.js -m64 -inline-idiv` -> `ja.ll`, plus aliases for the names C uses (`exports.txt`: the same `global`/`equ` names as the x86 build, `gl_loc_*` of `GUEST_LABEL`); clang `-O2`. Before that the script marks the cpu block (the guest registers) `noalias` in every function of the IR and gives the timer checkpoint the block as an argument (`SR_CheckTimer_cpu`), so that LLVM can keep registers in host registers across the game's memory accesses.
4. The host: the shared C files from `source/build/host-sources.txt`, the chosen backend, the Windows OS layer and `host-llasm.c` (in place of `startup.asm`) with `/DJA_LLASM=1`, SR's `llasm-support` C files (not `llasm_int.c`), linked `/machine:x64 /base:0x10000000 /fixed /dynamicbase:no /largeaddressaware:no`: every address stays below 2 GB, so a game address is the host address. Code that keeps a game pointer must keep 32 bits (`guest_ptr()` / `guest_addr()`), never a C pointer in game memory.

Tests: `run-scenario.ps1 -Exe temp\out-llasm\ja-llasm.exe` (and `run-all.ps1 -Exe`), as for the x86 build; `-NoWindows` leaves out the window captures (needed for `-Unpatched`, which has no zoom). `JA_HOOK_TRACE=<file>` writes every hook call and interrupt with the virtual time, to find where two builds' runs part. `node source\llasm\tools\tmpcheck.js temp\out-llasm\in\seg01_code.llinc` checks for temporaries read before written (0 expected).

Speed: `JA_PROFILE=<file>` (either build, Windows) samples where the game thread runs about every millisecond and writes the actual image base and `<address> <count>` lines every five seconds. `node source\llasm\tools\profile-report.js <file> temp\out-llasm\ja-llasm.map` (or `temp\out\ja-host.map`) resolves samples using the matching linker map, including when Windows relocates the image. For an older relocated capture, append the report size and runtime base in hexadecimal, for example `40 0FFB0000`. The llasm functions are `internal` in the IR, so the map names them. Routines the llasm build has in C for speed are listed in `source\llasm\host-routines.txt` (with `external_procedures.sci` and `inc\ja-host.llinc`).

## Linux (32-bit x86)

Not yet tried on a Linux machine; the build description and the Linux layer follow how SR's own Linux runtimes are built (`source\third_party\SR\games\*\SR-*\SConstruct`: NASM `-f elf32`, `-m32`, no PIE). On a 64-bit x86 Linux with multilib:

```
sudo apt install gcc-multilib g++-multilib nasm cmake      (Debian/Ubuntu names)
# PowerShell 7: https://learn.microsoft.com/powershell/scripting/install/installing-powershell-on-linux
# SDL 3.4+ for i386: the distribution's libsdl3-dev:i386 where available, otherwise build SDL3
#   with -m32 (cmake -DCMAKE_C_FLAGS=-m32 ...) into a prefix
cmake -S source -B temp/out/cmake-linux -DCMAKE_TOOLCHAIN_FILE=source/cmake/linux-i686.cmake -DCMAKE_BUILD_TYPE=Release \
      -DJA_EXE=/path/to/JA.EXE [-DSDL3_DIR=<prefix>/lib/cmake/SDL3]
cmake --build temp/out/cmake-linux
temp/out/cmake-linux/ja-host                                    (libADLMIDI.so is copied next to it)
```

What the Linux build does differently:

- **Symbol names.** The listing and `startup.asm` name the C side the Win32 way (`_HostTickImpl`, `_guest_entry`). For ELF, `cmake/elf-names.cmake` writes a file of `%define _name name` lines that NASM pre-includes (`-P`); the listing itself is not changed. Checked on Windows: `ja.asm`, `startup.asm` and SR's `asm_*.asm` assemble with `-f elf32` (the same 369 warnings as `-f win32`), and every undefined symbol of those ELF objects is defined by another of them or by the host's C files, with no duplicate definitions.
- **Link.** `-no-pie` (the listing holds absolute addresses), `-Wl,-z,noexecstack`, run path `$ORIGIN`. The translated code section `cseg01` is made writable and executable at start with `mprotect` (`__start_cseg01`/`__stop_cseg01`), where Windows uses `/SECTION:cseg01,ERW`.
- **Fixed memory.** Video memory at 0xA0000 and the DOS start-up area come from `mmap(..., MAP_FIXED_NOREPLACE)`. A clash makes the start fail with exit status 102 as on Windows; the launcher then starts the program again (up to 8 times), without the copy Windows needs.
- **Faults.** SIGILL (the guest's interrupt table), SIGSEGV (BIOS data area at 0x400, and in/out, which Linux reports as a general-protection fault) and SIGTRAP (single-step traces) go to the same handler as Windows' exceptions, on a 1 MB signal stack.
- **File names.** The game asks for DOS names (`DAT\TILES0.DAT`); the Linux file layer turns backslashes into slashes and looks each missing path part up without regard to case, so the extracted disc and the saves work on a case-sensitive file system.
- **Console.** `"debugConsole": 1` / `JA_CONSOLE=1` mirrors the log to the terminal the game was started from.

Known open points: the patch scripts build their paths with backslashes (`'..\..\out\seg01.inc'`); whether PowerShell on Linux accepts all of them has not been checked. SR itself must build with the system's C++ compiler (it is SR's own portable code).

## Test hooks (both hosts)

`JA_HIDE_DISPLAY`, `JA_PROBE_EVENTS` (key, move, down, up, rdown, rup, wheel <notches up> <notches down>, blur (the window loses the focus: held buttons are released), close, capture), `JA_CAPTURE_PREFIX` (`capture n 0` the 320x200 frame, `capture n 1` the window as composed, `capture n 2` the window as shown), `JA_CAPTURE_MS`/`JA_VGA_CAPTURE`, `JA_RECORD_INPUT`/`JA_REPLAY_INPUT`, `JA_CONSOLE`, `JA_WRITE_ROOT`, `JA_CD_ROOT`, `JA_SOUND_CFG`, `JA_MUTE`, `JA_INPUT_PROBE`, `JA_LAUNCH_TEST*`, `JA_PROFILE`. A window capture (`capture n 1`) is composed by the host core in both hosts, so the two give the same file for the same game state. `capture n 2` of a hidden window shows whatever the system has (Win32) or the rendered picture (SDL).
