# FreeFlow Launchpad

An open-source multi-emulator launcher for Xbox Series X|S (Developer Mode) and Windows. One app holds a
library of your own games and runs each console inside itself, with a shared controller setup, one
in-game menu (press **View + Menu** while playing), save states and original box art.

| Console | Emulator | Core |
| --- | --- | --- |
| Nintendo 3DS | Azahar | `ff_core_3ds.dll` |
| GameCube, Wii | Dolphin | `ff_core_dolphin.dll` |
| Wii U | Cemu | `ff_core_wiiu.dll` |
| Nintendo 64 | Project64 | `ff_core_n64.dll` + four plugin DLLs |
| NES, SNES, Game Boy, Game Boy Color, Game Boy Advance, Nintendo DS | Snes9x, mGBA, Mesen 2, melonDS | `ff_core_retro.dll` + libretro DLLs |

Games, BIOS files, firmware, encryption keys and save data are **not** included and not downloaded. You
supply them. Cover art is downloaded only when you allow it (GameTDB and libretro-thumbnails).

## Status

Early: builds and boots games on Windows; the Xbox build is under test. See [PROGRESS.md](PROGRESS.md) for
what has been verified and on which platform, and [docs/XBOX-INSTALL.md](docs/XBOX-INSTALL.md) for installing
on a console.

## Building

Requirements: Windows 10/11, Visual Studio 2022 with the UWP and C++ workloads, CMake 4.3.2, PowerShell 5.1.

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Cores all     # every core + the launcher
powershell -ExecutionPolicy Bypass -File tools\register.ps1             # register on this PC for testing
```

Sign a package for Xbox (set your own certificate password; no default is shipped):

```powershell
$env:PFX_PASSWORD = '...'
powershell -ExecutionPolicy Bypass -File tools\package.ps1
```

## Repository layout

- `apps/FreeFlowLaunchpad`: the launcher (UWP, Dear ImGui over Direct3D 11).
- `apps/FreeFlowLaunchpad/core/`: `ff_core.h`, the C interface every emulator core implements.
- `cores/retro`: the classic-consoles core and its libretro frontend.
- `cores/n64`: the Nintendo 64 core (Project64) with its video, audio, input and RSP plugins.
- `tools/`: build, register and package scripts; `tools/windows-launcher` is the source of a small double-click EXE for Windows.
- `docs/`: install and test guide.

## Emulator sources are not in this repository

The emulators themselves (Dolphin, Cemu, Azahar, Project64, mGBA, Mesen 2, melonDS, Snes9x) are several GB, so this repository holds only FreeFlow's own code: the launcher, the cores and plugins that wrap each emulator, and the scripts. To build, place each emulator's source under emulaters/ (names the scripts expect: `Azahar-UWP-UWP`, `Cemu-UWP-uwp-d3d12`, `dolphin-uwp-uwp`, `project64`, `new/*`). The changes FreeFlow makes to those trees are marked `FreeFlow` in the code; a script to download and patch them automatically is planned, not done. The build has not been verified from a clean checkout of this repository.

## Legal

The project is licensed under the GNU GPL v3 (see [LICENSE](LICENSE)). Components keep their own licences;
see [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md). The Snes9x SNES core is a separately licensed, personal-use-only component (see that file). Nintendo and other trademarks belong to their owners.
This project does not distribute copyrighted games or system files.

## Download and install

**[Download FreeFlow-Launchpad-Xbox-0.6.0.0.zip](https://github.com/Grayso5/Freeflow-Launchpad-UWP-All-In-One-Emulater/releases/download/v0.6.0/FreeFlow-Launchpad-Xbox-0.6.0.0.zip)** (59 MB, pre-release) · [all releases](https://github.com/Grayso5/Freeflow-Launchpad-UWP-All-In-One-Emulater/releases)

1. Put your Xbox Series X|S in **Developer Mode** and open **Device Portal** in a browser on your PC (`https://<console-ip>:11443`).
2. Unzip the download. In Device Portal go to **Apps > Add**, choose `FreeFlowLaunchpad.msix`, and add `Microsoft.VCLibs.x64.14.00.appx` as the dependency.
3. If Device Portal says the certificate is untrusted, trust `FreeFlowLaunchpad.cer` first, then install again.
4. Put your own games under the app's `LocalState\ROMs\<console>` folders (`NES`, `SNES`, `GB`, `GBC`, `GBA`, `NDS`, `N64`, `3DS`, `GameCube`, `Wii`, `WiiU`). Games must be unzipped. No games, BIOS files or keys are included.

The full steps are in `INSTALL.txt` inside the zip. This is an early build: Xbox testing is ongoing.
