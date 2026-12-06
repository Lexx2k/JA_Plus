# JA.EXE native Windows feasibility

Static recompilation can translate some DOS executables into native Windows code without the original source tree or DOSBox. The installed Jagged Alliance executable has a 32-bit protected-mode payload, so that approach is technically relevant. A working JA1 build and a way to drive a 3D renderer from JA1's game state remain unverified. [SR project](https://github.com/M-HT/SR)

## Executable identification

REA's `open_binary` identified `D:\Games\Jagged Alliance\JA.EXE` as a DOS MZ executable for x86. It reported SHA-256 `93c51ff785d228c31837cd8048319a9a7e01e13e7cb06af62c0be61476559fe6`.

A separate read-only header check found a DOS/4G marker in the executable and a valid-looking Linear Executable (LE) header at file offset `0x37D4C`. The LE header declares 136 pages, two objects, and an entry point in object 1 at offset `0x56F6C` within that object. Those observations are consistent with a DOS/4G-family stub preceding a 32-bit x86 game image. A format-aware analysis needs to distinguish the stub from the protected-mode payload. [Open Watcom Programmer's Guide](https://open-watcom.github.io/open-watcom-v2-wikidocs/cpguide.html#DOS4GW__Linear_Executables)

REA's `inspect_native_load_image` returned `provider_unavailable`. Its Windows Ghidra adapter rejected this DOS MZ target, and no IDA provider was configured. REA identified the outer file format and hash. Payload metadata came from the separate header check. Code, relocations, and runtime behavior remain unverified.

## Windows execution and 3D rendering

A native build produced through static recompilation would still need Windows-side equivalents for the DOS and hardware services used by the original program, such as graphics, input, timing, audio, and disc access. SR uses executable-specific information and support code for its supported games. Jagged Alliance is absent from that list. [SR supported games and build layout](https://github.com/M-HT/SR)

A 3D engine would need scene and simulation data such as tile positions, units, and animation events. A graphics compatibility layer that presents the existing framebuffer can display the original pixels. Editable models, lighting, and camera motion require a separate interface to scene state and an asset pipeline. The executable inspection established the file layout. It did not establish whether the original simulation exposes a suitable boundary for that interface.

## Comparable projects

- **SR** uses the original executables for several native recompilations, including the DOS versions of X-COM and Albion. It is the closest precedent for the executable-first approach. [SR source and documentation](https://github.com/M-HT/SR)
- **Jagged Alliance 2/1 Metavira** brings the first campaign to the JA2 Night Ops engine. It is a related engine conversion with a different foundation from the DOS executable. [Bear's Pit project page](https://bears-pit.com/work/jagged-alliance-1-brought-back-to-a-new-life-by-team-night-ops/)
- **JA2 Stracciatella** is a cross-platform runtime and modding base for the sequel. It uses JA2 game data and is a reference for modernizing a related engine. [Project site](https://ja2-stracciatella.github.io/)
