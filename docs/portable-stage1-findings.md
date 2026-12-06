# Portable route, stage 1: findings

Written 2026-11-29 (night) for stage 1 of `portable-source-plan.md`. The experiment ran outside the repository; its scripts and the hand-written pieces are in `source/experiments/stage1/` (see the end). Screenshots of the game are not tracked (copyrighted art); they stay in the scratch folder of that night.

## Result

- The **unpatched** game builds as **native x86-64 Windows** in two ways, and both reach the main menu:
  - **SR's x64 output** (NASM, 64-bit) with a minimal 64-bit host. It also loads a saved game and reaches the tactical map, with frames matching the 32-bit build.
  - **SR's llasm output**, converted to LLVM IR by `llasm.js` (a Node port of SR's `llasm/llasm.d`, because there is no D compiler on this PC) and compiled by clang 22. Its main-menu and new-game difficulty frames are **byte-identical** to the x64 build's.
- The same LLVM IR compiles without errors for **aarch64 Linux** and **arm64 macOS** (`-ptrofs` mode for macOS). So ARM is reachable at compile level. Nothing was run on ARM, Linux or macOS.
- The llasm build also loads the combat save (`source/tests/saves/combat-1`) and reaches the tactical map; captures 20, 27 and 31 s after the load are byte-identical to the x64 build. A first attempt crashed; see "Save-load fault" below.

## Answers to the plan's questions

### Does SR produce complete listings with our profile?

- **x64 output**: not with the x86 profile. SR stops on 12 unsupported instructions (`outsb` ×6, `fpatan`, `sidt`, `smsw`, `lsl` ×2, `jecxz`). It also needs the 44 "code reached only through pointers" fix-ups (`fixup_interpret_as_code.sci`), the int386 table, two high-byte registers that clash with r11, the tile-program `call rsi`, and a `cr0` define. Final x64 profile: 50 replacement lines, 44 fix-ups, 15 aliases.
- **llasm output**: the x86 profile gives 88 errors (69 "unknown flags on start of region", 19 instruction errors), and all x86-text replacements are unusable. A dedicated llasm profile makes an **unmodified** SR translate `JA.EXE` with 0 errors and 9 warnings:
  - `external_procedures.sci` (29): the sound-library redirects.
  - `fixup_interpret_as_code.sci` (44): same as x64.
  - `instruction_replacements.sci` (32, llasm syntax, original x86 in comments): the overlapping `66 A9` trick, mouse handler entry and exit, 8-bit `mul`, x87 rounding and `fpatan` (C helpers), `sidt`/`smsw`/`lsl`, `cr0` moves, the `outsb` palette loops, `jecxz`, two unterminated segment-move regions, the int386 stub table.
  - `instruction_flags.sci` (164): SR's llasm backend cannot follow processor flags across region boundaries. These entries were derived automatically (`tools/flagfix.js` from a disassembly of the code bytes) plus 3 by hand. They are checked only by SR accepting them and by the runs above.
  - Two small text fixes before `llasm.js` (`llasm-post.sh`).

### What does the generated form look like, and how would patches be written?

- **x64**: almost the current x86 text, with `PUSH32`/`POP32`/`CALL`/`RET` macros, `esp` → `r11d`, no `ah`–`dh` together with r11, no `jecxz`/`loop`. Host calls cannot be cdecl `call _HostX` any more (the C side uses the 64-bit ABI); they become a one-line `HOST_HOOK HostHook_x` whose C function receives the saved registers. Of our 48 patch scripts, 41 use `esp`, 39 push/pop, 20 call host C functions (42 calls), 16 use `jecxz`/`loop`. Mostly mechanical edits.
- **llasm**: each basic block is a `proc` ending in `tcall`; three-address instructions; explicit flags. Example:
  ```
  proc loc_10045
  ;mov al, [loc_92DD4]
  load8z tmp0, loc_92DD4, 4
  and eax, eax, 0xffffff00
  or eax, eax, tmp0
  ```
  Patches have to be rewritten, but calls into C are natural (`call HostMapEnemyDrops tmp1, esi, tmp3`, typed arguments, no register saving). Example port: `patch-map-drops.ps1` → `source/experiments/stage1/patch-port/patch-map-drops.llasm.ps1` (13 x86 lines → 6 llasm lines + 1 extern); compiled for x86-64 Windows and arm64 macOS, not run.
- **Recommendation**: keep text replacement with anchor checks as the mechanism, but let each patch insert only a short call into a C function and move the logic to C. The same C then serves the x86, x64 and llasm builds. Doing this on today's x86 listing first reduces stage 3 to re-anchoring hook lines.

### Fixed low addresses and 32-bit guest pointers in a 64-bit build

- x64 output and llasm `-m64` ("direct" mode) keep guest addresses as host addresses. The host links at 0x10000000 with `/fixed /dynamicbase:no /largeaddressaware:no`, so image and allocations stay below 2 GB; pointers handed to the game are checked with `P32()`; VGA is `VirtualAlloc(0xA0000, 0x20000)`. Windows places the first thread's stack over 0xA0000 in such a process, so the game runs on a second thread. DOS PSP/environment go into the first free 64 KB block in 0x20000–0x80000; the low BIOS area is served by the read/write-memory callbacks.
- **Tile and item-icon programs** (x86 machine code inside the game's data files, executed in place) only work in x64 because their bytes happen to be valid 64-bit code (`call rsi`). For llasm/ARM they need an interpreter or a C rewrite. The main menu does not use them.
- llasm `-ptrofs`: guest addresses are offsets from `cpu->_pointer_offset`. Needed on macOS arm64, where the low 4 GB cannot be used. **Run on Windows x86-64** (`source/experiments/stage1/llasm/ptrofs/`): the exe is linked with ASLR, so it lands above 4 GB; the host puts a 4 GB guest window around the image (16 MB below it, 64 KB aligned, moved in 1 MB steps if taken); data segments stay in the image and `ptr_initialize_pointers(offset)` fills in their stored addresses; host C code converts with `G(a)` = offset + a and `P32(p)` = p − offset (range-checked) at every DOS, DPMI, mouse, sound-thunk, int386, tile-program and callback boundary; DOS memory comes from a 512 MB arena in the window; VGA is guest 0xA0000 = offset + 0xA0000, so no profile change was needed. Main menu, new game and tactical map from the combat save are byte-identical to the `-m64` build in 28 of 28 comparisons, also with the image at guest 0x83400000 and with every free byte below 4 GB reserved (as macOS's __PAGEZERO does). The same IR compiles for arm64 macOS. Left for a real Mac: a POSIX host, a window search with `mmap`/`mach_vm_region` as SR's Apple code does, and the build with the macOS SDK.

### Speed

ns per call of the game's `sprintf` / ns per pixel of a remap loop, both called from C:

| Build | Timer checks | sprintf | remap |
|---|---|---|---|
| x64 | none | 151–158 | 1.44–1.46 |
| x86 (32-bit twin) | none | 143–145 | 1.44–1.45 |
| x64 | flag test only | 1068–1821 | 6.6–12.8 |
| x86 | flag test only | 1083–1940 | 7.0–11.4 |
| llasm x86-64 | none | 393–402 | 1.48 |
| llasm x86-64 | C counter increment | 462–489 | 1.53–1.57 |

Translated x64 code is as fast as x86. llasm matches on the pixel loop and is about 2.6× slower on call-heavy code. In all builds the timer check costs more than the code itself; llasm's check is the cheapest because it needs no flag save. The check used by the real `japlus.exe` was not measured.

## Recommendation

- **Stage 3 is realistic.** The llasm profile exists, the host glue is small (the x64 experiment host unchanged plus about 150 lines of `glue.c`), and the whole game compiles for ARM. The large part is still the 48 patch scripts (about 12,400 lines).
- **Target llasm**, because only llasm reaches ARM and macOS. Keep the x64 build as a fast reference for comparing behaviour.
- **Before stage 3**: settle the tile programs (a minimal interpreter exists, see below); move patch logic into C hooks while still on x86; run `llasm/fix-tools/tmpcheck.js` after every profile change.

## Not tried

No runtime on ARM, Linux or macOS (`-ptrofs` ran on Windows only). No sound in the 64-bit experiment hosts (stubs). No patched-game 64-bit build (one patch ported, compiled, not run). `llasm.js` output was never compared with the D original. Wine/CrossOver test of `japlus.exe` not done.

## Save-load fault

Loading a save first crashed the llasm build in `loc_51A24` (bad list pointer from `loc_229C78`). Two causes, both in hand-written llasm replacements; SR, `llasm.js` and the derived flag entries were not at fault:

1. The replacement for `test cl, bh` at `loc_27BF0` had the operands of `cmovz` in the wrong order (llasm is `cmovz cond, dst, a, b`). It OR-ed an unwritten temporary into eflags and set the direction flag, so the next `rep movsd` in the game's `fread` copied the save buffer backwards. Found by dumping guest memory at every read of `quick.sav` in both builds (first difference right after the first `fread`), then logging eflags, then a build that checks eflags after every write. Fix: `cmovz tmpcnd, tmp2, ZF, 0`. `llasm/fix-tools/tmpcheck.js` flags temporaries that are read before they are written; it finds exactly these two reads in the old listing and none in the fixed one.
2. The map tiles in `DAT\TILESn.DAT` are x86 machine code that `loc_52DC8` runs in place (`call esi`). A replacement at `loc_52DD8` now calls `ja_tile_program`, a small interpreter in `llasm/run/glue.c` for what tile code consists of (`mov byte/word/dword [edi+disp], imm`, `add edi, ebx`, `ret`; anything else stops with exit code 105).

After both fixes: load and tactical map byte-identical to x64; a walk order afterwards differs in 107 of 64,000 pixels at 42 s (animation timing), no faults, and no bad eflags in a checking build over the whole run; main menu and difficulty screen still byte-identical.

## Files

`source/experiments/stage1/` holds the experiment's scripts and sources as they were used. They still contain absolute paths of the scratch folder they ran in and take SR, NASM and SR's support files from `third_party`. See its `README.md`.
