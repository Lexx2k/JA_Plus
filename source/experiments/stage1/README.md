# Stage 1 experiments (portable route), 2026-11-29

Material from the stage 1 feasibility check; findings in `docs\portable-stage1-findings.md`.
All scripts carried the absolute paths of the scratch folder they ran in, shown here as `<scratch>`
(`C:\Users\<user>\AppData\Local\Temp\claude\...\scratchpad\stage1`) and of this worktree; adjust them
before use. The game folder `D:\Games\Jagged Alliance` is only read.

## x64\ - unpatched game as native 64-bit Windows (SR x64 output)
- `host64.c` - minimal 64-bit host (cut-down copy of source\host\host.c + host-timer.c): DOS/DPMI, files, timers, keys, mouse, VGA frame as BMP captures, no window/sound; also the JA_BENCH micro-benchmarks and two HOST_HOOK examples.
- `startup64.asm` - glue to SR's x64 register model (RunGuest/CallGuest, SR_CheckTimer, AIL thunks, int386 dispatch, ja_host_hook).
- `gen.sh` - runs SR (OUTPUT_TYPE OUT_X64) on JA.EXE with `profile\`, applies `patch-listing.sh`, assembles with NASM (win64).
- `patch-listing.sh` - listing patches as one inserted `HOST_HOOK <C function>` line each (port of patch-map-drops + a demo hook).
- `build-host64.cmd` / `build-host64-nocheck.cmd` - compile and link ja64.exe at /base:0x10000000 /fixed /largeaddressaware:no.
- `profile\` - SR profile for x64: the x86 profile plus fixup_interpret_as_code.sci (44 entries), 13 more instruction replacements, cr0 define, HOST_HOOK macro.
- `nocheck\macros.inc` - ACTION macros without SR_CheckTimer (benchmark variant; assemble with it in place of profile\macros.inc).
- `run-host.sh` - hidden, muted probe run (JA_HIDE_DISPLAY, JA_PROBE_EVENTS, captures to PNG).
- `addr2loc.sh` - maps a fault address in ja64.exe back to the listing line.
- Needs `source\third_party\SR\SR\x64-support\` (used unchanged).

## x86-twin\ - the same host built as 32-bit, for the speed comparison
- `gen32.sh`, `build-host32.cmd`, `build-host32-nocheck.cmd`, `startup32.asm`, `profile\` (x86 profile + int386 entries).

## sr-build\ - SR builds used
- `build-sr.cmd` - builds SR.exe from a copy of source\third_party\SR\SR with MSVC.
- `SR_defs.h-llasm.diff` - the only change for the llasm build (OUTPUT_TYPE OUT_LLASM); the x64 build uses OUT_X64.
- `x64-SR_full_x64_instr.c.diff`, `llasm-diag-*.diff`, `list-SR_main.c.diff` - diagnostic variants (list every unsupported instruction / failing region instead of stopping; list invalid code fix-ups). Not needed with the finished profiles.

## llasm\ - llasm route (SR llasm output -> llasm.js -> LLVM IR -> clang)
- `llasm.js` - Node.js port of source\third_party\SR\llasm\llasm.d (no D compiler on the PC); adds `--keep-going`.
- `profile\` - SR profile for llasm output; with it the unmodified SR (OUT_LLASM) translates JA.EXE with 0 errors (`sr-llasm-translate.log`).
- `inc\extern.llinc`, `inc\macros.llinc` - game include files for llasm.js.
- `llasm-gen.sh` - runs SR (llasm) with the profile; `llasm-post.sh` - two text fixes for llasm.js, then converts; `compile.sh` - clang -O2 -c for a target triple.
- `clang-compile-results.txt` - the full listing compiled for x86-64 Windows, i686 Windows, aarch64 Linux and arm64 macOS.
- `undefined-symbols.txt` - what an llasm build needs from a host (84 symbols with ja_tile_program, see below).
- `llasm-js-sr-games-check.txt` - llasm.js run on SR's own Albion/Warcraft llasm sources.
- `tools\le-code.js` (code bytes of JA.EXE for llvm-objdump), `tools\flagfix.js` + `merge-flags.js` + `manual-flags.sci` (how instruction_flags.sci was derived), `flagsites.js`, `classify.js` (earlier diagnostics).
- `bench\harness.c`, `bench\build-bench.cmd`, `bench\bench-llasm-run*.log` - two translated game functions called from C in an llasm x86-64 build (result check + timing). Built from a profile copy with two extra global aliases (loc_75668,guest_sprintf and loc_52481,guest_remap_rect).
- `run\` - the llasm build of the whole game linked into a Windows x86-64 exe (jall.exe) that reaches the main menu:
  `make-run.sh` (SR -> text fixes -> llasm.js -m64 -> clang -O2), `build-run.cmd` (cl/link: x64\host64.c unchanged + `glue.c` + SR's llasm-support C files),
  `glue.c` (RunGuest/CallGuest/SR_CheckTimer/int386/x87 helpers/29 sound-library thunks on SR's llasm CPU block), `ja-host.llinc` (llasm procedures for int386 and the thunks), `thunks.txt`.

## patch-port\ - one patch ported to the llasm listing
- `patch-map-drops.llasm.ps1` - source\patches\patch-map-drops.ps1 as text replacement on the llasm listing (calls a typed C function).
- `host-map-drops-hook.c` - the C side.

## evidence\
- `x64-main-menu.png`, `x64-title-sheet.png`, `x64-new-game-intro.png`, `x64-tactical*.png`, `x64-vs-x86-tactical-sheet.png` and run logs from the earlier session; `verify-x64-main-menu-0229.png` + log from the rebuild in this session.
- `bench-*.log` (earlier session) and `verify-bench-*.log` (this session): x64 vs x86 twin, with and without timer checks.
- `x86-twin-vga-mapping-failure.log`, `verify-x86-twin-vga-mapping-failure-0236.log`: the 32-bit twin cannot always map 0xA0000.
- `llasm-main-menu.png` + `llasm-main-menu-run.log`: llasm build at the main menu (frame byte-identical to the x64 build's `verify-x64-main-menu-0229.png`); `llasm-title-5s.png`.
- `llasm-new-game-sheet.png`, `llasm-new-game-run.log`, `x64-new-game-run.log`: Enter on START NEW GAME, then the difficulty screen; all three captures byte-identical between llasm and x64 builds.
- `llasm-load-save-fault-run.log` vs `verify-x64-load-save-run.log` / `verify-x64-tactical-0248.png`: loading quick.sav works in the x64 build and faulted in the llasm build (fixed, see "Save-load fix" below).

## Save-load fix (llasm build), 2026-11-29 03:00-03:30
The llasm build now loads `source\tests\saves\combat-1\quick.sav` and plays the tactical map; captures are byte-identical
to the x64 build (`evidence\fix-llasm-vs-x64-tactical-sheet.png`: top = 31 s after load, bottom = after a walk
order at 42 s, which differs in 107 of 64000 pixels from animation timing). Main menu and the three new-game
captures stay byte-identical to the x64 build and to the earlier llasm captures.

Two causes, both in the hand-written llasm parts, not in SR, llasm.js or the derived flag entries:
1. **Garbage in eflags (the reported crash).** `llasm\profile\instruction_replacements.sci`, entry `loc_27BF0`
   (`test cl, bh`) used `cmovz tmp2, tmpcnd, ZF, 0`. llasm's operand order is `cmovz cond, dst, a, b`
   (llasm.d line 3025), so it read the uninitialized temporary `tmp2` as condition, overwrote `tmpcnd`, and
   then OR-ed the uninitialized `tmp2` into eflags. eflags became e.g. FFFFF77E: DF set. The next
   `rep movsd` in fread (loc_75919, copying the save file buffer into loc_FA958) then copied backwards, so
   the merc records stayed empty and the list at loc_229C78 was garbage -> fault in loc_51A24.
   Fixed: `cmovz tmpcnd, tmp2, ZF, 0`.
   Evidence: `evidence\fix-llasm-bad-eflags-at-save-read.log` (SAVEREAD lines: guest eflags FFFFF77E at every
   save read in llasm, 00000246 in x64), `evidence\fix-llasm-dbgfc-before-fix.log` (a build with a check after
   every eflags write: first bad value right after listing line 121309 = that replacement),
   `evidence\fix-llasm-eflags-check-run.log` (same check on the fixed build, tactical + walk: no bad value).
2. **Tile programs (next fault after 1).** The map tiles in DAT\TILESn.DAT are x86 machine code run in place
   (`call esi` in loc_52DC8; the x64 build makes that buffer executable). An llasm build cannot run them, so
   a new replacement `loc_52DD8` calls `ja_tile_program` (C interpreter for mov byte/word/dword
   [edi+disp], imm / add edi, ebx / ret, in `llasm\run\glue.c`; declared in `llasm\inc\extern.llinc`).

Changed: `llasm\profile\instruction_replacements.sci` (loc_27BF0 fixed, loc_52DD8 added),
`llasm\run\glue.c` (ja_tile_program), `llasm\inc\extern.llinc` (funcv ja_tile_program $),
`llasm\undefined-symbols.txt`. Same changes in the working copies `llasm-profile\`, `llasm-inc\`, `llasm-run\`.

`llasm\fix-tools\` (how it was found):
- `patch-host.js` + `patch-flags.js` make `host64-dbg.c` from x64\host\host64.c: with `JA_DUMP_DIR` set it
  dumps the guest data segment, conventional memory and DOS blocks at the open of quick.sav, before every
  read from it, at its close and at a fault, and logs `SAVEREAD n count dest flags`. `build-dbg.cmd` links it
  with the x64 objects (ja64-dbg.exe) and the llasm objects (jall-dbg.exe).
- `cmpdump.js` compares two dumps, ignoring data pointers that differ by the data-segment offset;
  `peek.js`, `find.js`, `sym.js` (symbolizes x64 return addresses with the map) helped read them.
- `dbgfc.c`: the eflags check (insert `call dbg_fc eflags, <line>` after each eflags write with awk, add
  `funcv dbg_fc flags, id` to extern.llinc).
- `tmpcheck.js <seg01_code.llinc>`: static check for temporaries read before written in a procedure
  (they are per-procedure allocas in llasm). Old listing: exactly the 2 reads in loc_27BF0; fixed listing: 0.
  Worth running after every profile change.

Note for differential runs: the llasm data segment sits at .data+0x30 (host64.c's globals first), the x64
build's dseg02 is its own page-aligned section. The game rounds some buffer pointers to 256 bytes, so dumps
of the two builds differ by more than a constant pointer offset; adding `align 4096` to `@dseg02` in ja.ll
(done only in the debugging builds) makes the layouts comparable. Not needed for correctness.

## llasm\ptrofs\ - llasm build in -ptrofs mode (guest window above 4 GB), 2026-11-29 03:25-04:00
The llasm IR built with SR's ptrofs flags (`-m64 -inline-idiv -pic -ptrofs`, as in SR's SConstruct) linked into
`jall-ptrofs.exe` (x86-64 Windows, ASLR, image above 4 GB). Guest addresses are 32-bit offsets from
`cpu->_pointer_offset`; the guest's 4 GB window is reserved above 4 GB (e.g. 0x7FF620570000). Main menu, the three
new-game captures and the combat save on the tactical map are **byte-identical** to the `-m64` build, also with the
image at guest 0x83400000 (guest addresses above 2 GB) and with every free byte below 4 GB reserved (as __PAGEZERO on
macOS arm64). No change to SR, llasm.js, the profile or the listing: the same `llasm-run\build\in` input as `-m64`.

Files:
- `make-ptrofs.sh` - llasm.js `-m64 -inline-idiv -pic -ptrofs` + clang -O2 (x86_64-pc-windows-msvc) -> `build\ja-ptrofs.obj`.
  Reuses `llasm-run\build\in` (or `regen`: SR + the make-run.sh text fixes again).
- `build-ptrofs.cmd` - cl/link: `host\host-ptrofs.c` + `host\glue-ptrofs.c` + SR llasm-support compiled with
  `/DPTROFS_64BIT /Dnullptr=0`, linked `/dynamicbase /highentropyva /largeaddressaware` (no /base, no /fixed).
- `host\make-host-ptrofs.js` - makes `host-ptrofs.c` from `x64\host\host64.c` by anchored text replacement (each
  change marked `ptrofs:`); `host\host-ptrofs.c` is its output. `host\glue-ptrofs.c` - llasm-run\glue.c plus the
  pointer-offset setup (changes marked `ptrofs:`).
- `run-ptrofs-checks.sh` - runs the -m64 and the ptrofs exe (3 window variants) through the menu, new-game and
  tactical sequences of the save-load fix runs and compares every capture; `pixdiff.js` counts differing pixels.
- `arm64-macos-compile.log`, `arm64-macos-undefined-symbols.txt` - the same ptrofs IR compiled for arm64-apple-macos11
  (clang -O2, 0 errors, Mach-O with __mod_init_func for the pointer initializer); the 86 symbols a host must provide.

How the addresses are translated (every boundary):
- **Window**: `setup_guest_window()` (host-ptrofs.c). llasm -ptrofs stores every code and data address as
  (host address - offset) in 32 bits, so the window must contain the exe image (SR's `initialize_pointer_offset`
  does the same). Window start = image - JA_PTROFS_GAP_MB (default 16 MB), 64 KB aligned, moved in 1 MB steps if
  taken; refuses an image below 4 GB. Guest 0-0x10FFFF reserved there, 0x10000-0x10FFFF committed, 0-0xFFFF no access.
- **Data segments / pointers in data**: stay in the image (they are inside the window); llasm emits them with 0 for
  every `daddr` and a constructor that registers `initialize_pointers`; `glue_set_pointer_offset()` sets
  `cpu->_pointer_offset` and calls `ptr_initialize_pointers(offset)`, which writes (address - offset) into each.
- **Host <-> guest in C**: `G(a)` = offset + (uint32)a (cannot leave the window), `P32(p)` = p - offset with a range
  check (exit 102). Used, unchanged in position, at all host64.c sites: DOS 09/3C/3D/3F/40/41/43/56 (strings and
  read/write buffers), 30 (startup block), DPMI 0100 (conventional blocks) and 0300 (real-mode register block),
  mouse 0C (handler address), sound-library returns (audio_dummy), PSP/environment setup, guest stack address.
- **llasm-support and glue**: `REG2PTR`/`PTR2REG` (llasm_cpu.h with PTROFS_64BIT) in rep movs/stos/cmps/scas,
  push/pop, x87 results, x86_int (register block on the guest stack), the sound/timer thunks (cdecl arguments on the
  guest stack), `ja_tile_program` (program and destination), `call_address` (host entry table compared by guest
  address), RunGuest/CallGuest (esp from the host's `stack_start`).
- **DOS memory (int 21h AH=48h)**: arena of 512 MB (JA_PTROFS_ARENA_MB) reserved in the first free range after the
  image inside the window, committed in 64 KB steps (host64.c used VirtualAlloc(NULL)). The game asks twice.
- **Low memory**: PSP at guest 0x20000 (first block host64.c tries), environment at +0x1000, its segment from the
  guest address; DPMI conventional blocks follow the PSP. BIOS data (0x2c, 0x417, 0x5c, ticks) still goes through
  the X86_Read/WriteMemProcedure callbacks into host64.c's `low` array, unchanged.
- **VGA**: guest 0xA0000 = offset + 0xA0000, committed with the low memory; the game's constant 0xA0000 needs no
  profile change because llasm adds the offset at every access. Captures read it through `video = G(0xa0000)`.
- **Code addresses**: timer callbacks and the mouse handler arrive as guest addresses; glue's `call_address` maps them
  to the c_ entry wrappers by `PTR2REG(entry)`. Tile programs are interpreted, so no data page needs to be executable.
- Diagnostics: `JA_PTROFS_BLOCK_LOW4G=1` reserves every free range below 4 GB first (any pointer truncated to 32 bits
  faults); the fault report adds the guest address of the faulting access.

Evidence (`evidence\ptrofs-*`): `ptrofs-checks.log` (full comparison run), main menu / new game / tactical PNGs of the
ptrofs build, `ptrofs-*-run.log` stderr logs with the window line.

Results: `evidence\ptrofs-checks.log`: 12 runs, all exit 0, no fault, no P32 range stop; 28 of 28 comparisons byte-identical
(7 captures x 3 ptrofs variants against a fresh -m64 run, plus the fresh -m64 run against the earlier fix-llasm-* runs).
The walk sequence (capture at 42 s) was also run: ptrofs differs from fix-llasm-walk in 174 / 74 pixels, but a fresh
-m64 run differs from it in 175, so that frame depends on timing, not on the build.
Problem found: the first check run (`evidence\ptrofs-checks-first-run.log`) failed once at start (exit 101, error 487)
with the 2100 MB gap, because the host then reserved the whole gap below the image and something was already mapped
there. The host now reserves only guest 0-0x10FFFF (like SR) and moves the window in 1 MB steps if that is taken; the
move itself was not triggered in the later runs, so that path is untested.

Left for a real macOS arm64 build: a POSIX/Cocoa host (host-ptrofs.c is Win32 throughout: files, timers, VirtualAlloc,
threads); the window search with mach_vm_region/mmap as in SR's Apple `initialize_pointer_offset` (the image sits just
above __PAGEZERO, so the free gap below it can be small; a fixed 16 MB gap is not safe there); 16 KB pages (all window
pieces are 64 KB aligned, so they fit); compile glue and llasm-support with the macOS SDK (C++ or nullptr defined);
link and run. No executable data is needed (tile programs interpreted), which suits the hardened runtime.
