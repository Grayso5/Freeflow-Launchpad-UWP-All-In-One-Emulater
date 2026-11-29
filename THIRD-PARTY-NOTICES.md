# Third-party components

Each component keeps its own licence. The copies in `emulaters/` are the sources the cores build from.

| Component | Used for | Licence | Status in this repo |
| --- | --- | --- | --- |
| Azahar (Citra fork) | 3DS core | GPL-3.0 | not in this repository (upstream source; see README) |
| Dolphin | GameCube and Wii core | GPL-2.0-or-later | not in this repository (upstream source; see README) |
| Cemu | Wii U core | MPL-2.0 | not in this repository (upstream source; see README) |
| mGBA | Game Boy, Color, Advance (libretro) | MPL-2.0 | not in this repository (upstream source; see README) |
| Mesen 2 (MesenCE) | Libretro core for NES (and others, see PROGRESS.md) | GPL-3.0 | not in this repository (upstream source; see README) |
| melonDS | Nintendo DS (libretro) | GPL-3.0 | not in this repository (upstream source; see README) |
| Project64 | Nintendo 64 core (GLideN64 is not used) | GPL-2.0-or-later | not in this repository (upstream source; see README) |
| Snes9x | SNES (libretro) | Snes9x licence: free for personal use, **no commercial use** | not in this repository; **not open source** (personal use only), see below |
| Dear ImGui | Launcher UI | MIT | in `apps/FreeFlowLaunchpad/third_party` |
| Lato | Interface font | SIL Open Font Licence 1.1 | in `apps/FreeFlowLaunchpad/Assets` |
| libretro API headers | Core interface | MIT | `cores/retro/include/libretro.h` |

## Snes9x (kept as a separate component)

Snes9x is kept as an optional, separately licensed component. Its own licence (`emulaters/new/snes9x-master/LICENSE`)
applies to it and to every binary built from it, and it allows **personal use only, with no commercial use**. It is
not open source and is not covered by the project's GPL-3.0 licence. The project's licence does not extend to it.

- It is built into its own DLL, `snes9x_libretro.dll`, loaded at run time. Nothing else in the project links to it.
- Anyone who redistributes that DLL must follow the Snes9x licence. Anyone who builds the project for commercial use
  should remove it (`tools/build.ps1` and `cores/retro/CMakeLists.txt`; SNES then runs on Mesen 2).
## Not included

Games, BIOS and firmware dumps, encryption keys, certificates and save data. Users supply their own.
