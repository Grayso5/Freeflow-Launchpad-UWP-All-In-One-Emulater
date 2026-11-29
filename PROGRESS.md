# FreeFlow Launchpad — Progress

Updated: 2026-11-28

## Scope

One UWP app for Xbox Series S|X that runs **ten consoles inside itself**, from four FreeFlow cores:

| Console | Codebase | Core DLL |
| --- | --- | --- |
| Nintendo 3DS | `emulaters/Azahar-UWP-UWP` | `ff_core_3ds.dll` |
| GameCube, Wii | `emulaters/dolphin-uwp-uwp` | `ff_core_dolphin.dll` |
| Wii U | `emulaters/Cemu-UWP-uwp-d3d12` | `ff_core_wiiu.dll` |
| NES, SNES, Game Boy, Game Boy Color, GBA, Nintendo DS | `emulaters/new/*` (Snes9x, mGBA, Mesen 2, melonDS) | `ff_core_retro.dll` + `cores\libretro\*.dll` |

N64 / `emulaters/XBM64-main` is out of scope (user decision). That folder also lacks every
dependency its CMake requires, so it was never buildable here.

## Running it on this PC

```bash
bash tools/build-host.sh Release      # rebuild the shell
bash tools/build-host.sh Release && bash tools/phase6/register.sh   # refresh the registered copy
powershell -Command "Start-Process 'shell:appsFolder\FreeFlow.Launchpad_fcyj9n61g9ycw!FreeFlowLaunchpad'"
```

Games go in
`%LOCALAPPDATA%\Packages\FreeFlow.Launchpad_fcyj9n61g9ycw\LocalState\ROMs\{3DS,GameCube,Wii,WiiU}`,
then **Rescan** in the library. The log is `LocalState\Logs\launchpad.log` next to those folders.
`register.sh` stops a running instance before it replaces the layout (the app runs out of
`build\appx`, so the folder is in use while it is open).

## 0.6.0.0 — six more consoles, covers, 3DS binding fix (2026-11-28)

| Item | Status |
| --- | --- |
| 3DS: a button picked in Controllers is saved (it was silently erased) | **Builds only** — cause found and fixed in code, not pressed on a real pad here |
| Classic consoles core `ff_core_retro.dll` (D3D11 picture, XAudio2 sound paced by the sound card, saves, states, in-game menu, options, bindings, fast-forward) | **Verified on PC** |
| SNES — Snes9x (`snes9x_libretro.dll`) | **Verified on PC**: Super Mario World boots, sound plays, states save and load |
| Game Boy / Game Boy Color / GBA — mGBA (`mgba_libretro.dll`) | **Verified on PC**: Pokémon Red (Super Game Boy border), Crystal and Emerald boot with sound, states save and load; acid2 reference tests also matched |
| NES — Mesen 2 (`mesen_libretro.dll`) | **Verified on PC**: Super Mario Bros. boots and plays its attract demo; states save and load |
| Nintendo DS — melonDS (`melonds_libretro.dll`, interpreter) | **Verified on PC**: Pokémon Platinum boots to its intro with sound and states; speed on Xbox and the touch cursor not tested |
| Library: one tab per console that has games (scrolling strip), new folders, cartridge sniffing | **Verified on PC** |
| Cover art for the new consoles (libretro-thumbnails by title; GameTDB for DS by game code) | **Verified on PC**: all six games got their original box art |
| Game Boy (SameBoy) | **Not built** — SameBoy needs Clang ("C++ Clang tools for Windows" in the VS installer); mGBA covers Game Boy/Color meanwhile, and the frontend already prefers SameBoy once its DLL exists |
| Nintendo 64 — Project64 core (`cores/n64/`, interpreter CPU, HLE RSP, glitch64 OpenGL video on Mesa, XAudio2 audio) | **Verified on PC with a homebrew test ROM only** (`tools\make-n64-test-rom.ps1`): plugins load, GL context, 60 fps present, in-game menu over the last frame, states save/load, 29 settings listed. **Untested with commercial games** (graphics accuracy, sound, input mapping, speed); Graphics options (aspect, filter, anisotropy, framebuffer) are written to the video plugin's settings but their effect is **not yet checked** |
| Everything on Xbox | **Untested** |

**Nintendo 64.** Extensions `.z64 .n64 .v64`, no BIOS needed. Project64 (GPL-2.0-or-later) runs inside `ff_core_n64.dll` with four FreeFlow plugin DLLs in `cores\n64\` (RSP, audio, input, video). The CPU is forced to the interpreter (no executable memory in UWP) and the RSP runs HLE with an interpreter fallback, so heavy games may be slow on Xbox. Settings follow the other cores: General (reset, CPU, limit, audio sync), Graphics, Audio, Controllers (A=A, B=X, Z=LT, Start=Menu, L/R=bumpers, C buttons=right stick). Developer logs: `n64.trace=1` in `LocalState\Cores\n64\n64.ini`; logs in `LocalState\Cores\n64\Project64\Logs\`. Config/rdb data is copied from the package on first start.
**Scope change (2026-11-28):** at the user's request PC Engine, Master System, Game Gear and WonderSwan were removed from the app (Mesen's code for them is still inside its DLL but unreachable). Games must be unzipped: `.zip` files are not scanned.

**How it fits together.** The launcher still sees one more FreeFlow core: `ff_core_retro.dll` says which
consoles it serves by checking which emulator DLLs are installed in `cores\libretro\` (the core scan ignores
that subfolder). At game start it loads the emulator for that console (the user can pick another in
General → Emulator, e.g. Mesen for SNES), runs it on its own thread, and presents with Direct3D 11 on the
launcher's window. The emulators expose the libretro C API; mGBA and Snes9x ship it, and FreeFlow adds it to
Mesen (`cores/retro/mesen/`, stepping Mesen one frame at a time through a small `Emulator::RunSingleFrame`
patch) and melonDS (`cores/retro/melonds/`, with a standard-library `Platform` layer).

**Settings in the in-game menu.** General: emulator choice, reset, fast-forward speed. Graphics: fit / integer /
stretch, aspect, smoothing. Audio: volume. Controllers: every button of the running console, "left stick also
moves the D-pad", fast-forward hold (LT), restore defaults. The console's own tab lists the emulator's options
(only those that apply to that console, grouped as the emulator groups them; on/off options are toggles).
Defaults are positional like the other cores (Nintendo A = Xbox B, B = Xbox A, X = Xbox Y, Y = Xbox X).

**DS on a controller.** Right stick moves a cursor over the touch screen, RT touches, left-stick click swaps
the screens (or picks the one shown in single-screen layout). Layouts: top+bottom, side by side, one at a time.
melonDS runs its interpreter: the JIT needs executable memory, which a UWP build must request differently;
the interpreter may be too slow for some 3D-heavy games on Xbox — an Xbox test decides.

**Saves and system files.** Saves go to `LocalState\Cores\retro\saves\` (Mesen keeps its own in
`…\system\Mesen\Saves\`). Optional files go in `LocalState\Cores\retro\system\`: `melonDS\bios7.bin`,
`bios9.bin`, `firmware.bin` (else melonDS's built-in FreeBIOS), `Mesen\Firmware\disksys.rom` for Famicom Disk
System games. Nothing is bundled.

**Changes to the emulators' own sources** (each marked `FreeFlow`): mGBA — UWP allocation/file-mapping calls,
no roaming-AppData lookup, `_WIN32_WINNT` raised to Windows 10 (its default hid the UWP APIs, and C's implicit
declarations had truncated `VirtualAlloc`'s pointer); Mesen — external frame stepping, synchronous video decode,
UWP-safe power/timer calls, NAT-UPnP stubbed; melonDS — MSVC built-ins header, two VLAs, an asm barrier,
`u8string` under C++20.

**Licences.** Mesen and melonDS are GPL-3.0, mGBA MPL-2.0. **Snes9x is not open source in the GPL sense**: its
licence forbids commercial use. Fine for personal use; it matters if the app is ever sold or bundled
commercially (Mesen's SNES core is the drop-in alternative).

**Diagnostics.** `ff_core_retro` writes `LocalState\Logs\retro-crash.txt` (faulting module+offset stack) on a
crash; offsets resolve against `build\retro\out\*.map` / `build\mgba\Release\mgba_libretro.map`. The self-test
(`autotest.txt`) now also takes a screenshot of the game (`shot_run<N>.png`), loads the state it saved, and
can hold buttons (`hold=B`).

Build: `powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Cores retro` (configures `build\retro` and mGBA's own
CMake build in `build\mgba` on first use).
## 0.5.0.0 — new look, cover art, 3DS input rewrite (2026-11-27)

| Item | Status |
| --- | --- |
| Red/black launcher redesign, new logo + tiles, controller-glyph prompts everywhere | **Verified on PC** (screenshots of every screen) |
| First-run guide (empty library), per-console empty states, "Starting…" screen | **Verified on PC** (empty-library hero not yet captured) |
| Original box art: user image → cache → GameTDB by game ID → libretro-thumbnails by title | **Verified on PC** (8 of 8 games got covers, incl. Wii U) |
| In-game menu restyle (toggles, chips, glyph hints, LT/RT paging) | **Verified on PC** (preview render); live over a game: Untested on Xbox |
| 3DS controller rewrite (host-fed input device, Nintendo-positional defaults) | **Builds only** — no 3DS game on this PC, no Xbox pad |
| Audio on Xbox | **Not fixed, not reproduced** — see below |
| Nintendo 64 — Project64 core (`cores/n64/`, interpreter CPU, HLE RSP, glitch64 OpenGL video on Mesa, XAudio2 audio) | **Verified on PC with a homebrew test ROM only** (`tools\make-n64-test-rom.ps1`): plugins load, GL context, 60 fps present, in-game menu over the last frame, states save/load, 29 settings listed. **Untested with commercial games** (graphics accuracy, sound, input mapping, speed); Graphics options (aspect, filter, anisotropy, framebuffer) are written to the video plugin's settings but their effect is **not yet checked** |
| Everything on Xbox | **Untested** |

**Audio.** GameCube and Wii U both play audible sound on this PC through the new build (measured with the
Windows per-process audio meter: peaks 0.75 and 0.41), so the code path is sound and the failure is
Xbox-specific. I could not find a cause by reading the three ports (all use plain XAudio2/WASAPI with
nothing special in the originals). What changed: the host game loop yields instead of sleeping (matches
the first build, where Dolphin audio worked), and every core now writes an `audio:` line to
`launchpad.log` at game start (backend, stream created or not, volume, muted). The next Xbox log decides.

**3DS input.** Azahar now reads the pad through a `freeflow` input device fed by the launcher every frame
(`ff_core_set_input`), instead of SDL joystick enumeration (which on Xbox could miss the pad or label buttons
differently). Defaults are positional like a real 3DS: A↔Xbox B, B↔Xbox A, X↔Xbox Y, Y↔Xbox X, L/R↔LB/RB,
ZL/ZR↔LT/RT, Start↔Menu, Select↔View, Home↔L3, Circle Pad↔left stick. Right stick moves the touch cursor
(R3 touches); C-Stick use is a menu choice. Old SDL-based bindings are replaced on the first start.

**Covers.** `src/Covers.cpp`: 3 worker threads, WIC decode to ≤300 px, 240-texture GPU cache with eviction,
`LocalState\Covers` cache (files + 14-day "not found" markers + title indexes). Toggle in MENU → Cover art
downloads. Sources: GameTDB (`art.gametdb.com`, by game ID) and libretro-thumbnails on GitHub (by title; used for Wii U).
Scanner now reads the real game ID inside RVZ/WIA/WBFS/CISO and 3DS cartridges.

Developer test hooks (`LocalState\autotest.txt`): `ui=wait5000;shot:name;nav:down;nav:menu;overlay:on;…` saves PNGs of any
screen to `LocalState\Logs\shot_<name>.png`.

## 0.4.0.0 — all three cores, controller input, in-game menu (2026-11-27)

Build from a clean checkout on this PC (no bash needed any more):

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Cores all   # cores + host
powershell -ExecutionPolicy Bypass -File tools\register.ps1           # PC test install
powershell -ExecutionPolicy Bypass -File tools\package.ps1            # signed .msix for Xbox
```

Xbox install and test steps: `docs/XBOX-INSTALL.md`.

| Item | Status |
| --- | --- |
| GameCube (Dolphin) boot, menu, settings, save/load state, quit, relaunch | **Verified on PC** |
| Wii (Dolphin) boot, menu, Wii tab, Wii Remote bindings, save state, quit | **Verified on PC** |
| Wii U (Cemu) boot + rendering, menu, 64 settings, quit, relaunch | **Verified on PC** |
| Switching Wii U → GameCube → Wii U → Wii U in one process | **Verified on PC** |
| 3DS (Azahar) core: mesa OpenGL 4.6 on the launcher's window, load error path, window handed back to GameCube | **Verified on PC** (no 3DS game available to boot) |
| Xbox controller actually driving a game | **Untested** — this PC has no Xbox pad; needs the console |
| Everything on Xbox | **Untested** — package 0.4.0.0 built and signed |

### Controller input fix (the "audio but no input" bug)
Root cause, from the user's log and LocalState: Dolphin writes an empty `GCPadNew.ini` on its first
start, so the old core saw "a profile already exists" and never bound the Xbox pad; it also used
input names WGInput does not have (`A` instead of `Button A`, `Up` instead of `Pad N`) and wrote no
Wii Remote profile at all. The core now compiles the original port's `DolphinUWP/InputMappingHost.cpp`
(no screens in it) and does exactly what the original app did: default Xbox bindings, per-player
assignment of `WGInput/<n>` pads, per-game profiles via `OnGameStarted`, Wii Remote + Nunchuk /
Classic per the game's database entry. Cemu and Azahar already read the pad themselves (WGI / SDL)
with their own default profiles.

### In-game menu (View + Menu)
ABI v2 (`core/ff_core.h`): settings carry `category`/`group`, new `FF_SETTING_BINDING` and
`FF_SETTING_ACTION`, and `ff_core_show_menu`. The host builds the menu (`src/GameMenu.cpp`): Game tab
(Resume, Save/Load State, slot 1-10, Quit to Launcher) plus one tab per settings category of the
running core (General, Graphics, Audio, Controllers, and GameCube / Wii / Wii U / 3DS). The core draws
it over the game with its own ImGui (`core/ff_menu_imgui.h`, shared by all cores) because the core owns
the swap chain while a game runs. Opening pauses the game and blocks game input; closing waits for
every button to be released before resuming, so nothing sticks or leaks into the game.

Bindings: A on a binding row → "Press the button for …" → the next Xbox input becomes the binding
(Y unbinds, "Restore default bindings" resets). Tokens (A, LB, LS_UP, …) are translated by each core
into its own syntax (Dolphin expressions, Cemu WGI control numbers, Azahar SDL params).

Settings mirror the original apps' settings pages minus what cannot work on Xbox:
Dolphin 108-115 (General, Graphics/Enhancements/Hacks, Audio, GameCube, Wii, Controllers with every
mapper option), Cemu 64 (CPU mode, language, V-Sync, async shaders, filters, scaling, volumes,
GamePad screen layout, bindings), Azahar (New 3DS, region, speed, resolution, shaders, filters,
screen layouts, touch cursor, audio, bindings, Circle Pad / C-Stick).

### Wii U core (`ff_core_wiiu.dll`)
`src/uwp/FFCoreWiiU.cpp` drives the port's `CemuHost` directly (no Cemu library screens). Small
guarded hooks: external overlay + pause in `CemuHost`, Cemu's own Menu+View quick menu suppressed,
storage root override (`LocalState\Cores\wiiu`), `ReleaseGraphics()` so the launcher gets the window
back, error text captured from `ShowErrorDialog`. Cemu stays initialized for the life of the process;
only its renderer is released between games (that is what made re-entry work). No save states (Cemu
has none) — the menu says so.

### 3DS core (`ff_core_3ds.dll`)
`src/citra_uwp/ff_core_3ds.cpp` + `emu_window_ff.cpp` (SDL-free window on the launcher's CoreWindow,
right-stick touch cursor, R3 = touch). Reuses `SetupUserDirectory`, `BootTitle` and
`SeedDefaultInputBindings` from `citra_uwp.cpp` and the port's `EmulationThread`. mesa-uwp's
`opengl32.dll`/`libgallium_wgl.dll` ship in the package root.

### Developer self-test
`LocalState\autotest.txt` with `launch=<substr>|<substr>` and `boot_seconds=N` makes the app boot each
game, open the menu, log every setting, toggle one, save a state, resume, quit, and repeat the first
game. Used for every "Verified on PC" line above. The file renames itself to `autotest.done`.

## Phase status

- [x] **0. Audit** — complete, approved. See `docs/PHASE0-AUDIT.md`.
- [x] **1. App shell, ROM scanning, library with titles and placeholder covers** — built and
  **Verified on PC** (launches, creates folders, loads the core, scans; UI not viewed, see below).
- [x] **2. Dolphin core (GameCube + Wii) inside the shell** — `ff_core_dolphin.dll` builds and
  the host launches it (**Builds only**, no game has been run).
- [~] **3. Azahar (3DS), then Cemu (Wii U)** — host side done (core registry); neither core DLL
  exists yet, see the Phase 3 section.
- [ ] 4. Settings overlay for all consoles
- [ ] 5. Covers, USB polish, suspend/resume hardening, error handling
- [ ] 6. Packaging (.msix), install guide, test report

Approved on 2026-11-27: GPLv3 outbound license, and Azahar shipping with SDL2 audio
(Cubeb/OpenAL/libusb disabled).

## Done

### Phase 0 results — all three ports build (status: **Builds only**)

| Port | Configure | Build | Artifact |
| --- | --- | --- | --- |
| Dolphin | 0 | **0** | `build/dolphin/Binaries/DolphinUWP.exe` (16.7 MB) + AppxManifest |
| Azahar | 0 | **0** | `build/azahar/bin/Release/citra_uwp.exe` (27.7 MB) + staged Mesa/FFmpeg DLLs |
| Cemu | 0 | **0** | `build/cemu/src/uwp/AppPackages/CemuUwp/Cemu_0.2.6.7_Test/Cemu_0.2.6.7.msix` |

Reproduce with `tools/phase0/build.sh <dolphin|azahar|cemu>`; logs in `logs/phase0-*.log`.

### Phase 1 — host app (status: **Builds only**)

`apps/FreeFlowLaunchpad` is a native C++/WinRT UWP app (no XAML): CoreWindow, D3D11 swap chain,
Dear ImGui interface, Xbox controller navigation. Build with `tools/build-host.sh Release`;
log in `logs/host-Release.log`.

Artifacts (Release, x64):

```
build/host/Release/FreeFlowLaunchpad.exe        712,192 B   PE32+ x86-64
build/host/Release/AppxManifest.xml             generated from Package.appxmanifest
build/host/Release/resources.pri
build/host/Release/FreeFlowLaunchpad/Assets/...  logos, fonts/Lato-Medium.ttf, fonts/OFL.txt
```

`BUILD_EXIT=0`, no compiler or linker errors. One warning: APPX1503 — the app manifest is not
used because no package is produced yet (see “Packaging” under Known problems).

What is implemented:

- **Shell**: `App.cpp` — CoreWindow, `IFrameworkView`, D3D11 device + `CreateSwapChainForCoreWindow`
  (`Renderer.cpp`), DPI/4K scaling via `DisplayFramebufferScale`, suspend/resume, size changes,
  pointer and keyboard events, `ExpandedResources`-style memory opt-in already in the manifest.
- **ROM folders**: `EnsureLocalRomsFolders()` creates `LocalState\ROMs\3DS`, `\GameCube`, `\Wii`,
  `\WiiU` on every launch (safe to repeat).
- **Scanning** (`Scanner.cpp`): walks the console folder, every removable drive that holds
  `FreeFlow\ROMs`, and every remembered folder. Identification is by **content** (3DS `NCSD`/`NCCH`
  /`3DSX`, GameCube `0xC2339F3D` at 0x1C, Wii `0x5D1C9EA3` at 0x18, WBFS, Wii U `WUP-`), then by
  console folder name, then by extension. Unreadable or unrecognised files are collected with a
  reason and shown on the Sources page. Scans run on a worker thread with the UI untouched.
- **Titles**: in-file name (GameCube/Wii disc header, 0x20) when present, else the cleaned
  filename (bracketed region/revision tags removed), with a per-game override slot already in the
  settings store for Phase 5. Product codes are read where the format has them.
- **Library UI** (`Ui.cpp`): All games, per-console tabs, Favourites, Recently played (from the
  settings store), search with an on-screen keyboard, D-pad/stick navigation with repeat,
  3–7 column responsive grid, generated placeholder covers (console-coloured gradient, console
  glyph), details strip, hint bar, toasts.
- **Sources page** (Menu): per-console counts, every source with availability and path, “Rescan
  everything” and “Add a folder…” actions, Device Portal upload steps using the live package family
  name, USB layout instructions, and the list of skipped files.
- **Persistence** (`Settings.cpp`): `LocalState\settings.dat`, tab-separated lines — favourites,
  play history, title overrides, remembered folders (future-access tokens). Survives app updates.
- **Logging** (`Log.cpp`): `LocalState\Logs\launchpad.log`, rotated at 2 MB.

Deleted as requested: `tools/phase0/vs-cmake.bat` and the stale probe build directories
(`build/azahar-cm4`, `build/azahar-probe-*`, `build/azahar-vc`). `build/{dolphin,azahar,cemu}`
were kept.

### Phase 2 — Dolphin core behind the C interface (status: **Builds only**)

`apps/FreeFlowLaunchpad/core/ff_core.h` is now the shared ABI: plain C, versioned, 24 entry
points covering create/destroy, init, load, run, pause/resume/stop, state, resize,
set_input, save/load state, events, settings enumeration/get/set and last_error. The host
resolves it with `LoadPackagedLibrary` + `GetProcAddress`, so no import library and no
Dolphin headers are needed on the host side.

**`ff_core_dolphin.dll`** — `emulaters/dolphin-uwp-uwp/Source/Core/FFCore`, 13,044,736 B, x64
UWP, exported symbols verified with `dumpbin /exports`, built with the pinned Phase 0 recipe.
It links `core` + `uicommon` + `windowsapp.lib` + `dxguid.lib`. It replaces
`DolphinUWP/EmulationSession.cpp` and `App.cpp`: **the DolphinUWP frontend is not compiled or
linked**, so the shipped binary contains no Dolphin library UI, quick menu, debugger, TAS,
netplay, achievements screen, controller mapper, updater or launcher. What the DLL does carry:
CPU/JIT, D3D11+D3D12 video backends, XAudio2 audio (`MMDevAPI`/`XAudio2_9` are its only
non-system audio dependencies), the UWP controller backend, saves, savestates and Dolphin's
config.

`FFCoreHost.cpp` supplies Dolphin's `Host_*` callbacks for a headless frontend: no window
resizing, no debugger updates, no title calls back into the emulator, GBA screens declined.
All core questions are answered "yes" and logged, so nothing ever blocks on a dialog.

Host side: `CoreApi` loads the DLL from `cores\`, checks `ff_core_abi_version` against
`FF_CORE_ABI_VERSION`, resolves every entry point and reports what consoles the core serves.
Pressing A on a GameCube or Wii game stops the host's renderer (releasing the swap chain for
the CoreWindow), parks the ImGui context, calls `ff_core_init` with the window ABI + pixel size
+ `LocalState\Cores\dolphin` as the user directory, then `ff_core_load`, and ticks
`ff_core_run` each frame until `FF_EVENT_FINISHED`. View+Menu held for 400 ms (or Escape) stops
the game; the host then rebuilds its renderer and returns to the library. Console-specific
games without a core still say so instead of launching.

Packaging: `tools/phase2/build.sh` builds the core, stages `ff_core_dolphin.dll` and the five
FFmpeg DLLs into `apps/FreeFlowLaunchpad/cores/`, copies Dolphin's `Data/Sys` (minus Themes)
to `apps/FreeFlowLaunchpad/Sys` (2178 files, 7.0 MB, deployed next to the executable where
Dolphin looks for it), then builds the host. `HOST_BUILD_EXIT=0`, `CORE_BUILD_EXIT=0`.

### Phase 3 — started: multi-core host, and what each remaining wrap needs

**Done this step — the host is now multi-core.** `CoreRegistry` scans `cores\*.dll` at launch,
loads every DLL that exposes the FreeFlow interface, unions the console bitmasks and routes each
game to the first core that advertises its console. A DLL that is not a core (the five FFmpeg
dependencies sit in the same folder) is skipped after its export check fails. `StartGame` keeps
the `CoreApi` it picked, so pause/resume/stop/run go to the right core even if another one is
loaded later. Adding `ff_core_3ds.dll` or `ff_core_wiiu.dll` is now a file drop plus its own
CMake target — no host change. `HOST_BUILD_EXIT=0`.

**Azahar (3DS) — seam identified, coupling is the blocker.** The reusable part is real and
small: `UWP::EmulationThread` (497 lines) owns the GL context thread and all core work, and
`Core::System::Load(emu_window, path)` at `citra_uwp.cpp:463` is the actual boot call. The
problem is `UWP::EmuWindow_UWP`: it creates an **SDL2 window** and gets its GL context from
mesa-uwp, which "locates the CoreWindow itself" (`emu_window_uwp.h`). It also includes
`citra_uwp/ui/imgui_manager.h` and `uwp_settings`, and the 3212-line `citra_uwp.cpp` mixes UI,
loading screens and boot. So a 3DS DLL needs either a new `EmuWindow` that renders into the
host's CoreWindow without SDL/mesa's window, or a stub `ImGuiManager` so the existing window
can be compiled GUI-free. That is a design decision about the 3DS renderer, not a wiring task,
and it must not be guessed at.

**Cemu (Wii U) — structurally the easier wrap.** Cemu keeps a core-side `WindowSystem` class
that `CemuHost.cpp` drives statically (`WindowSystem::GetWindowPhysSize`, `ShowErrorDialog`),
while `src/uwp/UwpWindowSystem.h` is only a small hook namespace (`SetCoreWindow`, `SetVisible`,
`SetActive`) — the same shape as Dolphin, where the core creates its own swap chain for the
window the host hands it. It also already ships core-adjacent implementations of the pieces a
DLL needs (`UwpAudioBackend`, `UwpInputProvider`, `UwpStorageService`). The work is a ~300-line
`ff_core_wiiu.cpp` plus a target that compiles those files and Cemu's core minus `UwpFrontend`
and its ImGui UI — but it has to be built and iterated against Cemu's 32 MB link, which is the
longest build in the project.

Recommendation: wrap **Cemu next** and leave Azahar until the 3DS window decision is made
(SDL2-owned window vs. a host CoreWindow surface). That is a change from the Phase 0 order
("Azahar, then Cemu"), and it is a schedule change, not a scope change.

### Phase 6 — packaging (status: **done** — signed `.msix` built)

**Solved 2026-11-27.** `apps/FreeFlowLaunchpad/AppWinmd.idl` declares the class and
`midlrt AppWinmd.idl /winmd FreeFlowLaunchpad.winmd /metadata_dir <SDK>\UnionMetadata\10.0.26100.0`
produces the 2 KB metadata payload that `Application/@EntryPoint` requires — no C++/CX anywhere in
the project. `tools/phase6/package.sh` assembles the layout, generates that winmd, packs with
`MakeAppx` and signs with `signtool` using `tools/certs/FreeFlowLaunchpad.pfx`.

Result: `build/msix/FreeFlowLaunchpad.msix`, 9,611,912 B, 2199 files, containing the exe, the
winmd, `AppxManifest.xml`, `Assets`, `Sys` and `cores` (Dolphin + five FFmpeg DLLs). Signer
`CN=FreeFlow`, thumbprint `23EA1F133BED2CA4859A9F0DD29AC0A4A2B80136`, valid to 2027-11-27.
`signtool verify /pa` reports an untrusted chain *on this PC*, which is correct for a self-signed
certificate: the console has to trust `tools/certs/FreeFlowLaunchpad.cer` first.

Packaging is the gateway to every real test: this PC has Developer Mode off (no
`AppModelUnlock` policy at all), so a loose `Add-AppxPackage -Register` cannot work, and on Xbox
the only route is a signed package through Device Portal.

Done: `tools/make-cert.ps1` creates the self-signed code-signing certificate the package needs
(subject `CN=FreeFlow`, matching `Identity/@Publisher`), exports `tools/certs/FreeFlowLaunchpad.pfx`
and `.cer`, and prints the thumbprint. `Package.appxmanifest` carries the required capabilities
(`codeGeneration`, `removableStorage`, `expandedResources`, `broadFileSystemAccess`), both
`Windows.Universal` and `Windows.Xbox` target families, the file-type associations and the Game
style assets.

What blocks packaging, precisely: `Application/@EntryPoint` must be present (APPX0501) when
`Executable` is, and MSBuild then requires a matching `.winmd` payload (APPX0702). Both reference
ports satisfy that by being C++/CX apps whose `App` ref class produces the winmd. This host is
native C++/WinRT with `wWinMain` and `CompileAsWinRT=false` (required — `/ZW` cannot be combined
with the `/std:c++20` the host uses), so no winmd exists. The obvious shim — one `public ref class
App` compiled with per-file `/ZW` — fails inside the toolset's own `vccorlib.h` under this
configuration and has been reverted. Remaining options, cheapest first: (a) describe the class
with `midlrt` from a small `.idl` so a winmd is produced without any C++/CX; (b) move the host's
App class into a separate C++/CX static library that is compiled as Windows Runtime Component;
(c) set `AppxPackage=false` permanently and deploy only from Visual Studio, which needs Developer
Mode enabled on the target. Option (a) is the one to try next.

### First real run — **Verified on PC** (2026-11-27 09:31)

Developer Mode was enabled, and `tools/phase6/register.sh` assembled a loose layout and registered
it (`Add-AppxPackage -Register`), PFN `FreeFlow.Launchpad_fcyj9n61g9ycw`, installed from
`build\appx`. No certificate is needed for loose registration; the `.msix` route is only for
Xbox and other machines.

What the running app proved, from `LocalState\Logs\launchpad.log` and the filesystem:

```
FreeFlow Launchpad starting
avcodec-60.dll / avformat-60 / avutil-58 / swresample-4 / swscale-7: not a core (skipped)
core loaded: dolphin Dolphin 2609.0
core dolphin serves 6 console(s)      <- FF_CONSOLE_GAMECUBE|FF_CONSOLE_WII
cores loaded: Dolphin Dolphin 2609.0
scan finished: 0 games from 1 sources, 0 files ignored
```

It stays alive and responsive (58 MB working set) with no crash, and it created
`LocalState\ROMs\{3DS,GameCube,Wii,WiiU}` and `LocalState\Logs\launchpad.log`. So the AppContainer
host, the CoreWindow swap chain, the ImGui frame loop, the core loader, the ABI version check and
the scanner all work on real Windows — the first time any of this has run.

Still not verified: the library's appearance (no screenshot was taken — the window is a UWP
surface, not a browser tab), controller input, and anything inside a game. `0 games from 1
sources` is correct: there are no images in `LocalState\ROMs` yet.

### 0.2.0.0 — UI input fixes (2026-11-27 09:45)

First user report from the PC build: the app runs without errors but nothing can be selected.
Two real defects, both in the host, were found by reading the input path:

1. `OnPointer` multiplied CoreWindow pointer positions by `dpi_scale` and divided by `scale`.
   CoreWindow positions are already in DIPs — the exact space ImGui draws in — so every click
   landed away from the card under the cursor. Hovering never focused a card and clicking
   launched nothing. Fixed: positions are passed through unchanged.
2. The tab pills were pure draw-list output with no hit target, so tabs could only be reached
   with the shoulder buttons or Q/Tab. Each pill now has an `InvisibleButton` behind it, and
   hovering lightens the label.

Also added: mouse-wheel scrolling (forwarded to `io.AddMouseWheelEvent`, three lines per notch),
and package version `0.2.0.0` so a console accepts the update over the installed 0.1.0.0.

Rebuilt and re-registered on this PC: process starts, stays responsive, log clean
(`core loaded: dolphin`, `scan finished`). The UI has still not been seen by me — the fixes
address input, not appearance, so any layout defect the user is seeing remains open until they
describe it.

### 0x80070002 on Xbox — missing VCLibs framework (2026-11-27 09:52)

First console launch failed with `0x80070002` (ERROR_FILE_NOT_FOUND). Cause: the host imports
`VCRUNTIME140_APP.dll`, `VCRUNTIME140_1_APP.dll` and `MSVCP140_APP.dll`, so the package declares
`<PackageDependency Name="Microsoft.VCLibs.140.00">`. Desktops already have that framework
installed, which is why the same bytes launched on PC; a retail Xbox does not, so the app's
runtime is missing at activation. `/MT` (static CRT) is not an option — MSBuild rejects it for
UWP with MSB8024 — so the framework package must be deployed alongside.

`build/deps/Microsoft.VCLibs.x64.14.00.appx` (896,581 B, version `14.0.33519.0`, exactly the
`MinVersion` the manifest requires) is now copied to `build/msix/` by `package.sh`.

Also fixed, and it would have blocked the retry: the generated `AppxManifest.xml` is only
refreshed by a packaging build, so it still said `0.1.0.0` and the console would have refused the
update as the same version. `tools/phase6/stamp.sh` now stamps the identity version and the
`EntryPoint` from `Package.appxmanifest`, and both `package.sh` and `register.sh` call it.
Package rebuilt: version `0.2.0.0`, stamped and signed.

### Environment facts (verified on PC)

- VS Community 2022 17.14, UWP workload + UWP VC workload, MSVC 14.44.35207, SDK 26100 + 22621.
- **CMake 4.3.2 is mandatory** for the cores. The VS-bundled CMake 3.31 cannot target UWP on this
  machine: it only recognises VS components named `...Component.Windows10SDK`, while this VS
  registers `Windows11SDK.22621/26100`.
- vcpkg bootstrapped from Cemu's vendored copy; its pinned baseline commit had to be fetched into
  that folder because it shipped without `.git`.
- Python 3.12 installed user-scope (Azahar's spirv-tools requires a real interpreter).
- The host app does not use CMake: a hand-written `FreeFlowLaunchpad.vcxproj` + MSBuild, because a
  UWP package (manifest, PRI, assets) is easier to control there. C++/WinRT headers come from the
  installed SDK, so no NuGet restore is needed.

### Per-port profile (summary; details in the audit report)

- **Dolphin**: CMake/C++23, `DOLPHIN_UWP` define, D3D11 + D3D12 backends (Vulkan compiled out),
  vendored 51 Externals + vcpkg `boost-asio`/`rapidjson` (`x64-uwp-static-md`), GPL-2.0-or-later,
  manifest already declares `Windows.Xbox`, `expandedResources`, `removableStorage`,
  `broadFileSystemAccess`.
- **Azahar**: CMake/C++20, ImGui UWP frontend, OpenGL via Mesa UWP d3d12 driver, dynarmic JIT with
  dedicated `uwp_compat_jit`, GPL-3.0.
- **Cemu**: CMake/C++20, `ENABLE_UWP=ON` (forces WindowsStore, wx GUI off), D3D12-only renderer,
  vcpkg manifest pinned to baseline `f0fb3ddb…`, MPL-2.0.

### License conclusion

No incompatibility. Outbound license for the app: **GPLv3** (approved). Cemu's MPL-2.0 files stay
available under MPL (MPL §3.3). Third-party assets vendored into the host app: Dear ImGui (MIT,
`third_party/imgui/LICENSE.txt`) and Lato (SIL OFL 1.1, `Assets/fonts/OFL.txt`) — both must appear
on the in-app Licenses screen in Phase 6.

## Next

1. **Device test for Phase 2** (needs an Xbox or a PC with a UWP deployment target): copy one
   GameCube image and one Wii image into `LocalState\ROMs\GameCube` and `...\Wii`, check the log
   `LocalState\Logs\launchpad.log`, and watch for the Dolphin boot. This is the missing half of
   Phase 2 — the code builds, nothing has booted yet.
2. Phase 3, in this order while the 3DS window question is open:
   a. `ff_core_wiiu.dll` from Cemu — target compiling Cemu's core + `UwpWindowSystem`,
      `UwpAudioBackend`, `UwpInputProvider`, `UwpStorageService`, minus `UwpFrontend`/ImGui.
   b. Decide the 3DS renderer surface (SDL2 window from inside the DLL, or a host CoreWindow
      surface for mesa-uwp), then `ff_core_3ds.dll` around `UWP::EmulationThread`.
   c. Re-run the A → library → B → library → A matrix once two cores exist.
3. Phase 4: the settings overlay, fed by each core's `ff_core_setting_*` list.
4. Phase 6: produce the `.msix` — try the `midlrt` route for the winmd payload first; everything
   else (certificate, capabilities, manifest, assets) is in place. Loose registration
   (`tools/phase6/register.sh`) already covers PC testing.
5. Boot a real game on this PC: drop a GameCube or Wii image into
   `%LOCALAPPDATA%\Packages\FreeFlow.Launchpad_fcyj9n61g9ycw\LocalState\ROMs\GameCube`, press
   Rescan in the library, and watch `launchpad.log` for `game started`.

## Decisions

- 2026-11-27 — N64 / XBM64 removed from scope per user request.
- 2026-11-27 — Pinned build recipe per core lives in `tools/phase0/build.sh`; CMake 4.3.2 required.
- 2026-11-27 — Azahar is configured with `ENABLE_CUBEB=OFF`, `ENABLE_LIBUSB=OFF`,
  `ENABLE_OPENAL=OFF`, `CRYPTOPP_DISABLE_ASM=ON` (approved).
- 2026-11-27 — Outbound license is GPLv3 (approved).
- 2026-11-27 — The host is native C++/WinRT + ImGui over a CoreWindow swap chain, matching what the
  three cores already present to, so `attach video surface` can pass the same surface down.
- 2026-11-27 — Host settings live in `LocalState\settings.dat` (tab-separated), not in the package,
  so favourites, history and remembered folders survive updates.
- 2026-11-27 — The host loads cores from `cores\*.dll` and routes per console (CoreRegistry); it
  never names an emulator. A missing console simply reports that no core is loaded.
- 2026-11-27 — The shared C ABI is `apps/FreeFlowLaunchpad/core/ff_core.h`, version 1, plain C.
  The host loads cores with `LoadPackagedLibrary` and resolves every symbol, so a core can be
  swapped or missing without relinking the host.
- 2026-11-27 — "Stripping the GUI" means the frontend is not part of the product: the DolphinUWP
  sources stay on disk as reference for later phases, but the core target links only `core` and
  `uicommon`. Nothing from `Source/Core/DolphinUWP` is compiled into `ff_core_dolphin.dll`.
- 2026-11-27 — Device Portal is the transport for pushing ROMs into `LocalState\ROMs`; the app
  shows the exact path and package family name and watches the folder. It does not implement a
  Device Portal client: Device Portal is a remote management endpoint, not something the app
  container can or should call.

## Known problems (0.4.0.0 — read these first; the older list below is partly superseded)

- Nothing of 0.4.0.0 has run on an Xbox yet; the controller fix is proven by code path and logs
  (bindings now resolve to real WGInput names), not by a pad press. Needs the console test in
  `docs/XBOX-INSTALL.md`.
- 3DS has never booted a real game here (no 3DS file on this PC). Init, error path and window
  hand-back are verified.
- Wii U: when the in-game menu is open, Cemu's overlay path clears the frame, so the menu sits on
  black instead of the paused picture. Resolution upscaling for Wii U is done by graphic packs, which
  the menu does not expose yet.
- The 3DS core links Azahar's frontend sources (its helpers live in `citra_uwp.cpp`), and Cemu's DLL
  links `UwpFrontend.cpp`; neither UI is ever shown. Splitting them out is cleanup, not a blocker.
- No bindings screen outside a game: bindings are edited in the in-game menu's Controllers tab.
- On a PC the app is suspended while minimized (normal UWP behaviour); the self-test then waits.
- `tools/*.sh` are the old bash scripts; the PowerShell scripts in `tools/` replace them.

## Known problems (before 0.4)

- **Nothing has been run.** No package has been deployed to a PC or an Xbox, so the shell, the
  scanning, the UI and the Dolphin core are **Builds only**: no boot, no controller input, no
  folder scan, no overlay, no GameCube or Wii title on screen. Audio, JIT and rendering all still
  need a device. Phase 2 is not "one GameCube and one Wii game booting" until that runs.
- **`ff_core_set_input` is accepted but not consumed by Dolphin yet.** The core uses Dolphin's own
  `InputCommon/UWP` backend, which reads the Xbox controller directly — the port's proven path.
  The ABI field is stored so the host contract is stable; Phase 4 moves all three cores onto
  host-supplied input.
- `ff_core_save_state`/`ff_core_load_state` always report success: Dolphin's `State::SaveAs`
  returns void, so a failed write is only visible in Dolphin's own log.
- The Dolphin core is one DLL for two consoles; per-console saves, states and configs come from
  the `user_directory` the host passes, but a single `LocalState\Cores\dolphin` tree is shared by
  GameCube and Wii until Phase 5 splits it.
- Phase 3's two DLLs are not written. The host is ready for them; `ff_core_3ds.dll` is blocked on
  the 3DS renderer-surface decision described above, `ff_core_wiiu.dll` is not started.
- `Sys\**\*` is globbed into the project as deployment content; an incremental build re-evaluates
  it, which is why the host build takes ~25 s rather than ~10 s.
- **No .msix yet.** `AppxPackage` is off: with `/WINMD:NO` there is no `.winmd`, and the Appx
  packaging target still lists `$(TargetName).winmd` as payload (APPX0702). The exe, manifest, PRI
  and asset layout are produced. Options for Phase 6: re-enable C++/CX-free packaging with a
  manifest-only project, or build the package from the layout with MakeAppx.
- `Settings.cpp` stores raw tab-separated text; a title override containing a tab or newline would
  be truncated. Titles come from filenames, so this is unlikely, but it is not escaped yet.
- `StorageApplicationPermissions::FutureAccessList` is used from the scan worker thread (MTA).
  Untested on device; if it throws there, remembered folders will show as unavailable.
- The A → library → B → library → A re-init matrix is untested; it needs the DLL ABI (Phase 2–3).
- Azahar has no audio except SDL2 in this configuration; must be confirmed on Xbox in Phase 3.
- Cores are still unmodified upstream binaries with their own frontends; stripping starts in Phase 2.
- Builds are slow: Cemu's first configure is ~46 min (vcpkg). Keep `build/` between runs.
- `du -sh` over the emulator trees takes >2 min; use targeted listing.
