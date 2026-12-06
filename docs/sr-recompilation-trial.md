# SR recompilation trial on Jagged Alliance 1

The original x86 and x64 trials stopped at the same overlapping instruction sequence. A later REA investigation and instrumented SR run located the cause. The x86 retry with two overlap annotations emitted assembly for the original payload. NASM produced a 32-bit Windows object file. The follow-up host linked a Windows executable that reached the original startup banner and read game data. The original host stopped during DOS audio-driver initialization. The current staged build starts directly on Windows, accepts Escape to skip the intros, and reaches playable Sector 60 with native music and sound effects. The sections below record the early trials and the final playtest in order.

## Input and procedure

- Input was the English GOG `D:\Games\Jagged Alliance\JA.EXE`, 932,827 bytes, SHA-256 `93c51ff785d228c31837cd8048319a9a7e01e13e7cb06af62c0be61476559fe6`. The hash matched the prior REA inspection after the trial.
- SR revision was `ac690ddf3010bc3d2c875cb1b5e8da4f53a8d5b3`. Both tools were built with Visual Studio's x64 MSVC toolchain. The x86 tool used the upstream default. The x64 tool changed only the upstream `OUTPUT_TYPE` selection in a scratch copy. [Pinned SR source](https://github.com/M-HT/SR/tree/ac690ddf3010bc3d2c875cb1b5e8da4f53a8d5b3/SR)
- Each run used `SR.exe "D:\Games\Jagged Alliance\JA.EXE" ja.asm` in a scratch directory without game-specific `.sci` files. SR accepts the original executable and follows the MZ/BW header chain to the embedded LE image at file offset `0x37D4C`. It reported two sections, matching the prior header inspection. The full executable preserves the stub and the original file offsets that SR's loader uses. [Pinned SR loader](https://github.com/M-HT/SR/blob/ac690ddf3010bc3d2c875cb1b5e8da4f53a8d5b3/SR/SR_loader.c#L415)

## Observed result

Both modes completed initial disassembly and the fixup pass. Full disassembly returned this diagnostic:

```text
Full disassembly...
Error: output not found - 0 - 0x65c0e
Error: 1
```

SR exited with status 6 in both runs. The diagnostic reports a missing internal output record at section index `0`, section-relative offset `0x65c0e`. The process stopped before assembly emission, so neither the assembler, the Windows linker, nor the game runtime was reached. The meaning of that address in the original program remains unverified. [Pinned full disassembly code](https://github.com/M-HT/SR/blob/ac690ddf3010bc3d2c875cb1b5e8da4f53a8d5b3/SR/SR_full_win32.c#L251) · [Pinned exit handling](https://github.com/M-HT/SR/blob/ac690ddf3010bc3d2c875cb1b5e8da4f53a8d5b3/SR/SR_main.c#L370)

SR's supported games supply version-specific annotations and native support code. The upstream repository has neither for this JA1 executable. The trial confirmed that SR can read the payload. It did not establish the cause of the missing record or which annotations and runtime support a complete translation would require. [Pinned SR game profiles](https://github.com/M-HT/SR/tree/ac690ddf3010bc3d2c875cb1b5e8da4f53a8d5b3/SR-games) · [Pinned native runtime sources](https://github.com/M-HT/SR/tree/ac690ddf3010bc3d2c875cb1b5e8da4f53a8d5b3/games)

The upstream checkout is under `temp/SR/`. The build scripts, binaries, and logs are under `temp/sr-probe/` for x86 output and `temp/sr-probe/x64/` for x64 output.

## REA diagnosis and overlap fix

REA analyzed the native Windows build of SR, since its Windows provider cannot load the original game format. It found the error string at `0x1400364C8`, its reference at `0x14000460A`, and the missing-record check in the disassembly routine. REA evidence records:

- String search `ev_908327dffc6eb3b5a333c94f96d160bf31c79d91cd54281a16ddb8b96bee4b34`.
- Cross-reference `ev_f19f85d6165a0d63409ae116ae1e14dc41f9704c18fd70db0d8e0b5cc72bbc5c`.
- Pseudocode `ev_64101bff21780624c59e3c1658e0c58f65db09362675d5413fed04a235902c3c`.

A separate instrumented SR build showed that two branches target section offset `0x65C0E`. The fall-through path decodes a four-byte instruction from `0x65C0C`, and SR deletes the internal output records for the three interior bytes. When SR later processes the queued branch target, that target's output record is missing. The original bytes at the target are also a valid two-byte x86 instruction. This is intentional overlapping instruction encoding in the input, with a fall-through entry and an entry at its third byte. The instrumentation log is in `temp/sr-probe/diagnostic/sr-ja.log`.

I used SR's existing `instruction_replacements.sci` support to retain the original four bytes and place an assembler label at the interior entry. The first retry reached an identical overlap at section offset `0x65C43`. With the same treatment at both sites, the unmodified x86-output SR tool returned exit code 0 and emitted `ja.asm`, `seg01.inc`, and `seg02.inc`. A standalone NASM check matched the original 15-byte instruction sequence at both sites. The test covers encoding and branch targets at those sites. It does not verify gameplay or the translated executable's full behavior. The annotations and retry logs are in `temp/sr-probe/overlap-retry/`.

## Windows assembly and link probe

NASM 3.02 was run in Win32 COFF mode with SR's common x86 includes and the action macros from the upstream Albion profile. Those macros were used to test assembly and expose runtime dependencies. Albion's runtime was not linked to the JA1 output. The first macro-enabled assembly rejected 130 forced short jumps because their targets were out of range in the generated layout. The retry let NASM select the encoding for ordinary conditional jumps and unconditional `jmp` instructions in a scratch copy. The original SR output stayed available for comparison. [SR x86 support](https://github.com/M-HT/SR/tree/ac690ddf3010bc3d2c875cb1b5e8da4f53a8d5b3/SR/x86-support)

NASM succeeded with `-O1 -f win32` and produced `ja-bounded.obj` (4,099,546 bytes). LLVM identified it as COFF-i386. NASM reported 351 diagnostic lines, and the emitted object has no runtime validation.

The direct link probe used `lld-link /machine:x86 /subsystem:console /nodefaultlib /out:ja-bounded-probe.exe ja-bounded.obj`. It exited with status 1. The CRT startup symbol was unresolved because the probe linked only the generated object. That object also has unresolved references to `SR_CheckTimer`, `_X86_InterruptFlag`, `x86_int`, and four x86 port I/O functions. SR's common assembly wrappers are available upstream. A working game would still need compatible host startup and implementations for the DOS and hardware services actually used. No executable was linked or launched. The retry after the overlap fix targeted 32-bit Windows.

The COFF object and the assembler and linker logs are under `temp/sr-probe/overlap-retry/`. The installed `JA.EXE` still matches the original SHA-256.

## Native Windows host trial

The translated code now links into `ja-host.exe`, a 32-bit Windows PE executable. Windows launched it directly and the original game code printed the Jagged Alliance 1.13 startup banner. The game did not reach its graphical menu.

The host reuses SR's x86 interrupt, port I/O, and low-memory wrappers. The added code supplies a Windows entry point, the translated program's stack and a DOS startup block, read-only file services, DOS allocation and selected DPMI services, an elapsed Windows clock, and software port values. The PIT writes were observed, but the host does not deliver periodic guest IRQs or emulate DOS audio hardware. The translated code section is writable and executable in this scratch build because the DOS startup writes into that section.

Two translation details affected startup:

- SR's Windows mode required an explicit alias for the original LE entry. A second alias marks the runtime's indirect output callback as code. Before that alias, SR copied the callback as raw data, including a relative call displacement that landed in the middle of an instruction after the layout changed. The trace is in `startup-indirect.log`.
- The compiled DOS runtime contains a 256-entry interrupt trampoline table with three-byte entries. The scratch build validates the original table and preserves its stride, using a host-handled trap for each entry. The handler dispatches to the same compatibility services as the SR wrapper. This allowed the program to pass the first DPMI call without executing raw DOS interrupts in the Windows process. [DPMI 1.0 specification](https://openwatcom.org/ftp/devel/docs/dpmi10.pdf)

The direct launch successfully opened files from the installation and the original CD image extracted into `temp`, including `D:\dat\tiles0.dat` and `D:\DAT\JAGGED.DAT`. It then read `sound.cfg` and `sbpro1.mdi`. During sound initialization, DPMI requested real-mode interrupt `66h` with `AX=0300h` and `AX=0301h`. This host has no implementation for the loaded driver's real-mode entry points. The translated program subsequently faulted reading address `0x00000001` and exited through the diagnostic handler with status 100. The evidence establishes the native startup, file access, and audio initialization boundary. Graphical rendering, sound, input, and gameplay remain unverified.

Host source, build scripts, PE output, the disc extraction, and logs are in `temp/sr-probe/windows-host/`. The latest trace is `startup.log` and the banner is in `stdout.log`. The installation was opened read-only by the host. The standalone launcher import check listed only `KERNEL32.dll`.

## Starting the scratch build from the project

Double-click `game/Start Jagged Alliance.cmd` to run the staged Windows prototype. The launcher sets the game working directory to the installed GOG copy and points the host at the disc extraction in `temp`. It keeps the console open after the process exits so the startup diagnostics are visible. Pass `--no-pause` for a scripted run. The staged executable is ignored by Git.

## Silent startup and the Windows display

The native launcher now supplies a scratch `SOUND.CFG` with both DOS driver selections cleared. The selected 82-byte layout was verified against the local GOG configuration. The native run skips `sbpro1.mdi` and reaches the original VGA startup and title data. The original installed sound configuration was used only as input to generate the scratch copy.

The Windows host supplies an indexed VGA framebuffer and DAC palette handling, a window, and basic keyboard and mouse polling. This first display build handled mouse polling. Native mouse callbacks were added in the input follow-up below. General DOS audio hardware remains unimplemented. Win32 calls run on the Windows stack so they do not overwrite the DOS program's smaller stack. Several confirmed indirect title and palette callbacks are marked as code in the SR profile so their relative calls are translated correctly.

The title sequence waits for a timer callback. The probe calls the original title callback from the host clock while the program is in that wait loop. This addresses the title wait. It does not provide general DOS interrupt scheduling.

The staged launcher was tested for 16 seconds. It initialized VGA mode 13h, uploaded palette entries, wrote non-uniform pixel indices, opened `FX\TITLE.BIN`, and continued running until the probe ended. The framebuffer captured three seconds into VGA mode displayed black. A visible title screen, the menu, and gameplay remain unverified. Logs and the captured framebuffer are under `temp/sr-probe/windows-host/`. The launcher uses the muted scratch configuration by default and requires the disc files in `temp`.

## Keyboard and mouse input

The intro polls the DOS keyboard event queue at `loc_9B64A`. The first Windows display build put key events in a separate BIOS buffer, so the intro could not receive them. The Windows message handler now writes five-byte records to the original 16-entry queue. BIOS keyboard calls use that same queue. The records carry the translated character, scan code, and modifier state.

The game registers a DOS mouse callback at `loc_68084`. The native bridge queues Windows movement and button transitions, converts client coordinates to the DOS coordinate range, and calls the translated handler on the guest stack. The translation substitutes the Windows call and return convention for the original DOS segment-register prologue and far return while preserving the handler body.

The staged executable was hash-verified against the probe build. In the probe, a Windows Escape message was consumed by the original keyboard code and set the intro skip flag to 1. Windows mouse messages reached the original callback as left-down and left-up. The guest reported coordinates `120,70` and recorded both button states. The probe ended after nine seconds without a guest fault. These checks cover input delivery and the skip request. Menu transitions and gameplay were not checked. The test log is `temp/sr-probe/windows-host/input-stage.log`.

The staged launcher still uses the muted sound configuration. Input delivery does not change the pending DOS audio-driver work.

## Native audio, fades, and launch logs

The current Windows host routes the game's Miles digital sample calls to a native PCM mixer and WinMM wave output. It routes the original XMIDI music data to libADLMIDI, built as a 32-bit DLL from revision `7e6e045d4e3f2614963a545e4bdfc95677e32673` with the Nuked OPL3 backend and DOSBox OPL disabled. Game sample data and music still come from the installed files. The launcher supplies a separate native sound configuration from `temp`. The installed `SOUND.CFG` is read only. [libADLMIDI source](https://github.com/Wohlstand/libADLMIDI/tree/7e6e045d4e3f2614963a545e4bdfc95677e32673)

The mixer opened the Windows output at 44.1 kHz and submitted buffers with non-silent XMIDI and non-silent PCM while the game was running. The probe observed the original music loading and playback through the main menu and intro. Native playback uses an OPL software synth and does not attempt to reproduce the exact original Sound Blaster instrument bank.

The Windows timer now schedules the original callbacks at the periods requested by the game, using the performance counter. The VGA retrace query also uses that counter. A host presentation cap of 60 Hz keeps the native window responsive without changing the source animation cadence. The main menu probe recorded 120 to 121 host presentation opportunities per two seconds. This measures the host and does not count unique game frames.

The crash screenshot from the prior build matched a read in the translated screen-copy loop. The address `0x000B00D7` is beyond the original host's 64 KiB allocation at `0x000A0000`. The current probe maps the conventional video aperture through `0x000BFFFF`. The DOS file bridge also supports file creation, writes, renames, and deletion within a local scratch overlay. The launcher points it at `temp/runtime-saves/`. Original game and CD files remain available for reads.

Each launcher run writes to `temp/launch-logs/`. A fault records the Windows image-relative offset, access type, address, guest registers, and stack. The executable build timestamp and loaded image base are logged at launch. The previous input build's linker map was saved as `temp/sr-probe/windows-host/input-build.map`.

The smoke test skipped the title and story intro, captured the original main menu, selected a new game, entered the office, and opened A.I.M. It hired Gary and authorized the helicopter fee without reproducing the old screen-copy fault. Screenshots and the run log are under `temp/sr-probe/windows-host/`. The later visible-window probe reported 120 actual paint calls in multiple two-second windows. The replay inputs use the original controls through the Windows message bridge. [Original game manual](https://www.mocagh.org/sir-tech/trophycase-jagged-manual.pdf)

## First tactical-sector load

The visible campaign test hired a mercenary, paid for transport, slept, and reached Day 1. The game wrote `OFFICE.SAV` and `DAY.SAV` into the probe's scratch overlay. The sector initialization opened its terrain, palette, and tile files. The first tactical draw faulted executing an address in the data section, RVA `0x00206CC4` in that build. The call target came from the tile renderer table at `loc_A8C48`. The original loader reserves and fills a 256 KiB buffer there.

The current build marks those 256 KiB executable with VirtualProtect, leaving the other translated data under its existing Windows page protections. The pre-change crash and runtime trace are in `playtest.log`, with symbols in `pre-tactical-build.map`.

## Staged build verification

The replay started with a new campaign, used Escape through the startup and story, hired Gary in A.I.M., slept, and deployed into Sector 60 on Day 1. There were no guest faults in that run. The first attempt at walking previewed the route. A second click confirmed the destination with the game's Safety Move option enabled. The original framebuffer captures in `tactical-13.png` and `tactical-14.png` show Gary moving east. The game window then closed normally. [Original manual, movement and Safety Move](https://www.manualshelf.com/manual/games-pc/jagged-alliance/user-guide-english/page-26.html)

The tactical trace recorded 120 actual window paints in each of 43 two-second measurement intervals. The maximum gap was 25.7 ms on entry. In the subsequent intervals, including the movement test, the maximum was 16.9 ms. This measures presentation timing on the test machine. The original game retains its own animation timing. The game loaded the tactical XMIDI track and the output log recorded non-silent music and effects during the campaign test, with no reported audio queue starvation. The OPL instrument mix can differ from the DOS driver.

The staged `game/Start Jagged Alliance.cmd` also passed a separate startup, Escape skip, main-menu capture, and normal-close test. Its `temp/launch-logs/ja-19138-10178.log` records exit status 0 and the checked build hash. The full replay, frame captures, and test saves are under `temp/sr-probe/windows-host/`. The staged build and the tactical replay executable matched SHA-256 `4BEC78A0E0FCC4E6FCDEB234AAA4C143A77B07549A9F19D93B65536C39A4841A`. A matching linker map is under `staged-maps/` in the same directory.

This verification covers the opening campaign through movement in the first sector. Longer tactical fights, later sectors, restoring a save, and exact fade-duration parity with the original DOS release remain untested. The staged launcher uses the local installation and the scratch disc extraction. Each launch writes its own diagnostic log.

## Windows cursor over the game

The VGA client handles WM_SETCURSOR by hiding the Windows pointer while mode 13h is active. The original game draws its own pointer in the framebuffer. The title bar and resize borders retain standard Windows cursors. A native message probe verified the VGA client, title bar, resize border, and default client cursor outside VGA mode. Its results are in `temp/sr-probe/windows-host/cursor-probe-native.log`.


## Main menu label assets

The three menu labels, including EXIT TO DOS, are pixels in `STARTEXT.PCC` inside the installed `DAT/OFFICE.DAT`. The archive entry starts at `0x400` and contains a 190 × 132 paletted image with two visual states for each label. The separate `MAINMENU.PCX` entry at `0x2D67C` contains the sky background. Decoding the two entries independently reproduced the lettering and backdrop. The scratch previews are `temp/sr-probe/windows-host/menu-startext.pcc.png` and `menu-mainmenu.pcx.png`.

REA found a separate literal `Exit to DOS?` at virtual address `0x5F3E39` in the staged 32-bit executable, with a reference at `0x454035` (string evidence `ev_efc3c8a1aef02a0ac43dd26fe61cf9873247621fc9364fc018c239404444e201`, cross-reference evidence `ev_68f8a236ce4961ac7be99466d484fea05fc5861079a64f0997e4fc05a31207ff`). The requested menu-only rename was conditional on the label being editable text, so the build retains the original label artwork.


### Windows menu update

The Windows launcher now starts with a 1280 × 800 client area, twice the previous width and height. The guest still draws in 320 × 200 and receives mouse input in its original coordinate space. On the main menu, the host identifies the original three option states from the guest pixels, draws the loose PNG sky backdrop, and renders custom bitmap glyphs on a 640 × 400 lettering layer and scales it with nearest-neighbor sampling. The faces keep the light-blue and off-white states. The shadows converge toward the menu center, with vertical offsets of roughly five VGA pixels on the top row, two on the middle row, and zero on the bottom row. The original software cursor is composited over the new text. The supplied 1280 × 800 sky is derived from the original 320 × 200 image.

The active override uses the loose backdrop file `game/data/menu/sky.png`. The launcher passes its directory to the host, which decodes the PNG through Windows Imaging Component. The original menu sprite serves as a cursor reference. The host draws and presents the current lettering itself. The tactical confirmation at `loc_9AE39` reads `Exit game?`. See [Artwork and PNG overrides](art-assets.md).

Clicking the main-menu Exit Game option exposed raw DOS cleanup instructions and unrelocated calls in the original exit handlers. The Windows build keeps the game's pre-exit flow, including the original main-menu fade, and hands its final termination request to the Windows host at `loc_382F6`. The host logs the goodbye message, releases native audio, and exits with status 0. The staged launcher verified both 1280 × 800 menu states and a clean click-to-exit with the game mixer muted. The final loose-PNG launcher check is in `temp/launch-logs/ja-23243-28554.log`. It records the PNG load, both captured menu states, and exit status 0. The default and highlighted captures are `temp/sr-probe/windows-host/loose-menu-staged-1.png` and `loose-menu-staged-2.png`.

Setting `JA_MUTE=1` for a test launch makes the mixer submit silent PCM to Windows while the internal music and effects continue to advance. Launching normally leaves audio enabled.

### Extracted art

`game/art/extracted/` contains 560 local assets and a `manifest.json` showing each source archive and entry name. The extraction includes 376 indexed PCX or PCX-compatible resources, 148 FLIC animations, and 36 additional files such as fonts, palettes, tileset lists, and original-format tile or terrain bundles. Files duplicated byte-for-byte between the installation and disc were skipped. PCC and numeric PCX entries have a `.pcx` suffix in the extraction for easier opening. The tile bundles still require format-specific decoding before their contents can be edited as individual images.

Both the extracted originals and the generated Windows art overrides are ignored by Git. Run `extract-game-art.cjs` from `temp/sr-probe/windows-host` to regenerate the local extraction from the installation and extracted disc.


## Tactical automap crash

The user launch log `temp/launch-logs/ja-16405-240.log` recorded a read at address `0x7` with EAX zero. REA decoded the corresponding fault at preferred address `0x43B827` as `mov al,[eax+7]` in the original tactical map renderer (evidence `ev_a3cbd60905d9dcf5f86dd2b2342677538043c6de463477100ab981ae6ecaf36c`). The file-backed PE build in that run was `8EAA1B80EC62D07ADDD316FF14981F7615ED92BAA0841870D5511D11BB8CBC53`.

In the relevant loop, metadata is absent for the first two rows. Both marker branches at `loc_23C6A` and `loc_23E20` now take their existing no-marker path to `loc_23E51` if the pointer is null. Valid metadata continues through the original marker code. The source patch is `temp/sr-probe/windows-host/patch-tactical-map.ps1`.

The muted baseline reproduced the fault with Insert in Sector 60. The patched run opened the automap with Insert, moved the cursor, switched to the full sector view with Tab, and switched back. Tactical Alt+X displayed `Exit game?` with NO and OK. The pre-fix reproduction, replay events, and initial fixed captures are under `temp/map-crash-probe/`. The tactical MAP button opens a different guard management map. Right-clicking to return from the automap was outside the script used for that first fix check.


The final loose-PNG executable, SHA-256 `5875B1D5568FC7D1AEB1F31FD0C85D1524EF41D2302D30F24B7C7E58CB710FC7`, passed the same muted replay. `temp/map-crash-probe/loose-png-overhead.log` records a 97-second run with no guest fault and a clean close. The captures `loose-png-overhead-9.png`, `-11.png`, and `-13.png` show the automap, full sector view, and confirmation. The separate launcher test verified the loose PNG override and both menu states at 1280 × 800.


## Menu lettering and fade continuity

The shadow measurement in `temp/sr-probe/windows-host/measure-original-shadows.cjs` compares the brighter state of the original sprite with the clean backdrop. The largest vertical offset is on the first line. The second line drops less, and the third line's visible extrusion is nearly horizontal. The renderer compresses successive shadow steps toward an anchor near the middle of the text, preserving the horizontal convergence. The block edges come from rasterizing the live font at twice the original game resolution and scaling without smoothing.

Native menu visibility now follows the original menu lifecycle. The title's item drawing routine reports highlight state directly, so intermediate VGA frames during mouse movement cannot switch the entire window to the fallback font. Cursor extraction is independent of the lettering layer. The native sky and lettering darken together using the current VGA fade level. Start New Game fades the menu before handing the display to the story intro. Continue hands over after its existing fade, and Exit Game uses its existing fade through termination. The translated source changes are in `patch-menu-lifecycle.ps1`.

The host now reserves the VGA memory aperture and the original startup block before Windows decodes the menu PNGs. This prevents the image decoder from taking virtual address space needed during DOS compatibility initialization.

The muted launcher probe sent 32 cursor moves across and away from the labels. Eight sampled captures had identical native text silhouettes outside the cursor area. Nineteen consecutive Exit Game captures matched a uniform dimming of the same menu down to roughly 5% intensity. A second muted probe captured Start New Game down to roughly 3% before the intro became visible. The paired captures and comparison script are in the scratch Windows host folder. The launcher exited with status 0. The launcher log is 	emp/launch-logs/ja-25839-21090.log. The staged executable SHA-256 is 9A21EDB887A70488DF21E068A64837CE0BCA33A45034A2AF0F5ADCA3591B9976.

### Buffered menu presentation

The initial fade and hover probes rendered a completed menu into their own screenshot surface. Those captures could miss a flash on the actual window. The menu painted the sky, labels, fade and cursor into the visible client in separate operations. The host now draws those layers into a client-sized off-screen bitmap and publishes the finished menu in one copy. The VGA client suppresses background erase, and the active native menu retains its last visible frame if a composition call fails.

The muted regression probe sampled the already presented Windows client. Across eight captures from a cross-row sweep, the sampled lettering mask matched all 52,894 pixels. In twelve same-row sweeps, the Exit Game highlight retained all 1,724 sampled bright pixels. Twenty-six presented frames tracked the Exit Game fade down to about 3% intensity. During the sampled interaction the host painted 120 frames per two seconds. The launch log is `temp/launch-logs/ja-26463-9651.log`.


### Cursor confinement and custom menu lettering

The host clips the Windows pointer to the game client while that window is in the foreground. Both edges of the Windows client map to the corresponding DOS coordinate limits, including in smaller windows. Focus loss, minimize, the Windows system menu, moving or resizing, and game exit release the clip. The game reacquires it on return to play. The ownership check preserves a clip that another application has taken over.

The confinement harness used real window geometry and exercised the window message handlers with simulated desktop cursor APIs. It covered focus changes, resizing, minimizing, menu loops, ownership changes, and both coordinate limits. The local shell has no access to the physical input desktop. See `temp/cursor-clip-probe-agent/probe-final.log`.

Live lettering now uses purpose-drawn block capitals with chamfered corners, tighter proportions and a lit bevel. It retains the per-row perspective shadows and buffered presentation. The launcher no longer uses `labels.png`. The original DOS sprite remains available in guest memory as a software-cursor reference.


The updated launcher opened and exited cleanly without `labels.png` in the override directory. The muted live-window test sent 32 hover moves and captured eight matching lettering silhouettes. It also captured 38 consecutive Exit Game fade frames through roughly 3% brightness. The preview is `temp/sr-probe/windows-host/beveled-final-60.png`. Launcher smoke log `temp/launch-logs/ja-28292-32215.log` records the staged executable SHA-256 `8FF1AAB43A219523F978B9C90368FDF920D23EAECC7978FAD0BA726AE6EC64C7`.


### Shader-based lettering

The original menu artwork served as a visual and color reference. Pairing solid highlighted face pixels with the same positions in the resting sprite gave median palette colors of RGB 144/192/232, 148/196/240, and 160/208/240 across the three rows. Bright face pixels used near-neutral white. The current renderer keeps the custom bitmap glyphs as its sole lettering mask and shades their edges with cooler highlights, a darker lower and right bevel, and stepped extrusion. Resting faces blend with the sky. Each row keeps its own shadow drop and shares the horizontal convergence point.

The editable shader is `game/shaders/main-menu.hlsl`. The Windows host compiles it beside the executable and draws it off-screen with D3D11 WARP. It caches the premultiplied 640 × 400 result per hover state. The Win32 host composites that layer with the sky and cursor, then presents the finished frame in one copy. The installed menu sprite remains the game cursor reference. The launcher uses the loose sky PNG.

The x86 shader fixture verified 640 × 400 BGRA output, transparency outside the glyphs, premultiplication and selection changes for all three rows. It also verified recovery after a missing shader file. See `temp/menu-shader-probe-agent/production-test.log`.


The staged Windows executable and current shader were tested with audio muted. The installed working directory resolved the shader beside the executable, and the D3D11 WARP path initialized at 640 × 400. The live-window test highlighted all three rows. Each repeated hover matched all 169,158 sampled presented pixels outside the cursor region. Forty consecutive Exit Game frames preserved the shaded lettering while dimming to about 3% intensity. The two-second paint samples returned to 120 after the initialization sample of 118. The run and captures are `temp/sr-probe/windows-host/shader-final.log` and `shader-final-60.png`. The separate launcher smoke run is `temp/launch-logs/ja-30140-20965.log`.


### Menu comparison refinements

The current build retains the custom glyph masks. The renderer scales their height from 14 to 16 VGA-equivalent pixels, expands their stroke coverage by one VGA-equivalent pixel, and reduces the gap between letters from three to two. The highlighted extrusion uses a darker neutral ramp. The shader samples the live sky PNG as a second texture and uses brightness with low color saturation to soften faces and shadows over clouds. The resting state uses stronger softening.

The updated comparison is `temp/sr-probe/windows-host/menu-original-vs-refined-shader.png`. It uses the original installed menu sprites on the left and captures from the tested Windows shader on the right, with matching scale and crop. The bottom row combines three separately verified hover states. Each pair of live captures matched all 62,128 sampled pixels outside the cursor regions. The capture run used muted audio. The backend texture test is `temp/menu-shader-sky-probe-agent/shader-test.log`.


### Plain menu typography

The current Windows menu uses plain Segoe UI Semibold drawn at client resolution. Pale-blue labels turn white on hover. The host composites the text with the sky and software cursor in the existing off-screen buffer. It presents a completed frame in one copy and retains the menu's original transition timing. The shader experiment is archived under `temp/sr-probe/windows-host/`, and the staged Windows build uses the system font path.


Muted verification captured all three white hover states and 37 consecutive Exit Game fade frames through roughly 3% brightness. The staged launcher started and closed cleanly under build SHA-256 `D19FAD029120A6F27196632BDA0EECEB80AF6E88491F7104251C5FE7E77A20A4`. The launcher log is `temp/launch-logs/ja-497-18038.log`. A presented menu capture is `temp/sr-probe/windows-host/plain-menu-final-60.png`.


### Menu outline and hover styling

The previous menu build used bold Bahnschrift with modestly condensed proportions. A two-pixel navy outline at the default 1280 × 800 client size keeps pale-blue lettering legible against the clouds. Hover changes the face to warm ivory and darkens the outline. The Win32 renderer draws the outline and antialiased faces into the existing menu back buffer before a single presentation.

### Original menu artwork with EXIT

The staged Windows menu reads the original indexed sky and the edited two-state label sheet from loose PNGs in `game/data/menu/`. The exit strip says **EXIT** in both states. The PNG contains the finished pixels, including the original sky where **TO DOS** appeared. The original menu code handles the label selection, cursor, palette and transitions. The client opens at 1280 × 800.

A muted run captured the resting menu and each highlighted row. Each 320 × 200 capture matched the source PNGs outside the software cursor. Clicking **EXIT** closed the process with status 0. The run log and presented PNG captures are in `temp/original-menu-trial/`. The first attempt hit the existing fixed-address VGA mapping error (Windows error 487, exit status 102). The second attempt passed. The staged launcher loaded both PNGs from `game/art` and closed with status 0 in `temp/launch-logs/ja-2933-8189.log`. The executable SHA-256 is `AD42BA7D0A0C1875AD003D72BD3108560D03516E1F3B2F8AD5B90D8953A8050B`.

### Window position and size

The Windows host stores the last window placement in `temp/runtime-saves/window-placement.txt` when launched from `game/Start Jagged Alliance.cmd`. It records changes when a move or resize finishes and on normal exit. A maximized window reopens maximized and keeps its previous restored size. Closing while minimized preserves the last visible placement.

The first launch uses the existing 1280 × 800 default client size. An invalid setting falls back to the default, and Windows brings a fully off-screen placement back into view. Muted relaunch tests compared the native window rectangles before closing and after reopening and covered the maximized, minimized, invalid-setting and off-screen cases. The test uses isolated saves in `temp/window-placement-trial/`.

### Office tooltip crash

The reported access violation is in `temp/launch-logs/ja-3083-11096.log`. REA mapped image offset `0x75E4A` to the translated rectangle copy at `loc_52AE0`. The office tooltip uses rectangle 13, a 91 × 11 pixel area. Its origin used the cursor Y minus 10, so the read started at `0x0009F4A7` when the cursor reached the top edge. The VGA framebuffer starts at `0x000A0000`. A muted run on the reported build reproduced the read at the same instruction one pixel away. See `temp/office-edge-baseline/stderr-1.log`.

The fix bounds the tooltip origin to X 0–229 and Y 0–189 before saving the background, drawing the text, or restoring the background. Cursor coordinates for hit testing are unchanged. The translation pipeline applies `temp/sr-probe/windows-host/patch-office-tooltip.ps1`.

In a muted test of the staged build, the cursor crossed all four corners, entered A.I.M., and returned to the top edge of the office. The office framebuffer was captured at the reported cursor position and the game closed cleanly. See `temp/office-input-trace-trial/office-return-confirm-1.log`.

### Input recording and replay

The launcher creates a matching `.log.input` file beside each log in `temp/launch-logs/`. It records milliseconds from the first graphics mode, DOS key codes and modifiers, game mouse coordinates and buttons, and the exception code and image-relative address when the guest fault handler runs. Each entry is written as it happens, so a crash leaves the preceding actions available after the process exits. Recording is limited to 32 MiB per launch. Setting `JA_RECORD_INPUT=0` before running the launcher disables it for that launch.

The replay uses elapsed time, so builds and animation timing can affect what the actions do.

A muted office session recorded 26 actions. Replaying the trace with a separate write folder produced five byte-identical VGA captures across the office and A.I.M. screens. The actions were also recoverable after forced process termination in a separate test. See `temp/office-input-trace-trial/verification.log`. The installed launcher created both the log and its input trace in `temp/launch-logs/ja-5755-21468.log` and exited with status 0. The staged executable SHA-256 is `9F25157CDA0480A755C75625912791390537F18ED6E6D4F1B7C961EEC0CC6B06`.

### Starting save snapshots

Before the game starts, the host copies the active save set from `temp/runtime-saves/` into the `.log.input.saves` directory beside the trace. It includes the numbered, office, day and quick-save `.SAV` files and `replay.rec` when present. The `snapshot.complete` file marks a finished copy, including sessions that started with no saves.

Set `JA_REPLAY_INPUT` to the absolute path of the `.log.input` file before running the launcher. The host copies that trace's snapshot into a new sibling replay folder and routes all replay writes to that folder. The saved snapshot and the live save folder remain available for subsequent launches. Older traces without a snapshot require `JA_REPLAY_START_SAVES` to point to the known starting saves. If neither source is available, the replay stops before starting the game. Replay still uses elapsed time, so use the original build when practical.

A muted test recorded a load of `game0.sav`, replaced the test profile's live file, then replayed the trace. The guest opened the archived file from the isolated replay folder, and the archived and replacement files kept their respective hashes. Both captured frames matched all VGA pixel indices. The second capture differed in 14 palette bytes. A profile without saves produced a completed empty snapshot. A trace without a snapshot stopped with exit status 104, and a supplied legacy save folder was copied into isolation. See `temp/trace-save-trial/load-recorded-1.log` and `temp/trace-save-trial/load-replayed-2.log`.

The installed launcher captured a byte-identical copy of the active save and exited with status 0. The test log is `temp/launch-logs/ja-7698-27010.log`. The existing fixed-address VGA allocation failed on the initial staged file, and the same binary passed after restaging. The staged build SHA-256 is `2E74A68B285BE32E3A595E266976EC0149013FBFAC401A48DEEE3361CD4233BF`.
