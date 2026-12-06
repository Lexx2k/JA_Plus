# Jagged Alliance 1 on modern Windows

The English GOG installation at `D:\Games\Jagged Alliance` runs the original DOS executable through DOSBox. The shortcut already provides a Windows entry point. No authorized native Windows build or source release for the first game was identified in the public sources checked on 2026-11-27. [GOG release](https://www.gog.com/en/game/jagged_alliance?countryCode=SY&currencyCode=USD) · [Steam Gold Edition listing](https://store.steampowered.com/app/283270/Jagged_Alliance_1_Gold_Edition/)

## Installed launch sequence

`Launch Jagged Alliance.lnk` launches `DOSBOX\DOSBox.exe` from the `DOSBOX` working directory with these arguments:

```text
-conf "..\dosboxja.conf" -conf "..\dosboxja_single.conf" -noconsole -c "exit"
```

The shortcut and the primary play task in `goggame-1207658689.info` agree on the executable, working directory, and arguments. The startup configuration in `dosboxja_single.conf` mounts the installation as DOS drive `C:`, applies `cloud_saves` as a writable overlay, and mounts the `JA1.gog` disc image as drive `D:`. Menu option **1** starts `JA.EXE`. Option **2** runs `SETSOUND.EXE` for DOS audio setup.

The installation includes `DOS4GW.EXE` and Sir-tech's version 1.13 release notes in `JA_113.TXT`. The release notes are dated 8 September 1995. The launch sequence was verified from the installed shortcut and configuration. Gameplay was not tested.

## Native Windows and 3D engine target

The target is a Windows application that runs without DOSBox or a DOS runtime and supports replacing or adding art in a 3D engine. The GOG installation supplies the DOS executable and game data. A source port depends on obtaining the original engine source and permission to modify it and use the relevant game assets.

With authorized source, the first milestone would be a native Windows executable with the original simulation and saves working. Keep the simulation and save formats independent of the renderer so a later 3D client can render the same world state and send input through the same gameplay interface. Store new art separately from the original data and map it to stable object identifiers so art revisions do not change gameplay or saves.

A separate project can use the same broad genre conventions in a modern 3D engine with original rules, levels, characters, dialogue, and art.

## Direct launch shortcut

`source\tools\Install-DirectLaunch.ps1` creates `Jagged Alliance.lnk` alongside the installed game. The shortcut uses the GOG DOSBox settings and save overlay, then runs `JA.EXE` without the DOS launcher menu. A launch check confirmed that DOSBox reported `JA` as the running program. The shortcut is a compatibility convenience. The native Windows and 3D engine work remains unimplemented.

## Project files

Keep documentation in `docs/` and local work files in `temp/`. The root `.gitignore` excludes `temp/` when the project is initialized as a Git repository. The installed executable, disc image, assets, and saves live in the separate game installation.
