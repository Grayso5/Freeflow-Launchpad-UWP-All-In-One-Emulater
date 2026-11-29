# Phase 0 — Audit Report

Date: 2026-11-27
Scope: three emulator codebases covering four consoles (N64 dropped at your request).
Status vocabulary used throughout: **Verified on Xbox**, **Verified on PC**, **Builds only**, **Untested**.
Nothing here is *Verified on PC* in the "runs" sense: a UWP package needs deployment to a target
device, so every result below is **Builds only**.

---

## 1. Scope

| Console | Codebase | Planned core DLL |
| --- | --- | --- |
| Nintendo 3DS | `emulaters/Azahar-UWP-UWP` | `ff_core_3ds.dll` |
| GameCube | `emulaters/dolphin-uwp-uwp` | `ff_core_dolphin.dll` |
| Wii | `emulaters/dolphin-uwp-uwp` | same DLL |
| Wii U | `emulaters/Cemu-UWP-uwp-d3d12` | `ff_core_wiiu.dll` |

Nintendo 64 (`emulaters/XBM64-main`) is excluded. It also could not have passed this phase: the
folder contains only `ports/uwp`, while its CMake requires `Externals/mupen64plus-core`,
`Externals/GLideN64`, `Externals/uwp-deps` and `References/RMG`, none of which exist in the checkout.

None of the three folders is a git repository (no `.git`), so submodules cannot be checked with
`git submodule status`. Dependency presence was verified directly on disk instead.

---

## 2. Toolchain

| Component | Version / path |
| --- | --- |
| Visual Studio | Community 2022 17.14.37906.3 |
| UWP workloads | `Microsoft.VisualStudio.ComponentGroup.UWP.Support`, `...UWP.VC` |
| MSVC toolset | 14.44.35207 (v143) |
| Windows SDK | 10.0.26100.0 and 10.0.22621.0 |
| CMake used | 4.3.2 (see §3.1 — the VS-bundled 3.31 **cannot** configure UWP here) |
| MSBuild | 17.14.60 |
| Python | 3.12.10, installed during this phase (Azahar's spirv-tools needs it) |
| vcpkg | 2026-05-27, bootstrapped from Cemu's vendored copy |
| Host | Windows 10 19045 x64, 8 logical cores |

Build entry point: `tools/phase0/build.sh <dolphin|azahar|cemu>` (logs in `logs/phase0-*.log`).
It always runs Release / x64 / `CMAKE_SYSTEM_NAME=WindowsStore`.

---

## 3. Results

| Port | Configure | Build | Artifact |
| --- | --- | --- | --- |
| Dolphin | exit 0 | **exit 0** | `build/dolphin/Binaries/DolphinUWP.exe` (16.7 MB) + `AppxManifest.xml` |
| Azahar | exit 0 | **exit 0** | `build/azahar/bin/Release/citra_uwp.exe` (27.7 MB) + staged DLLs + `AppxManifest.xml` |
| Cemu | exit 0 (46 min, vcpkg) | **exit 0** | `build/cemu/src/uwp/AppPackages/CemuUwp/Cemu_0.2.6.7_Test/Cemu_0.2.6.7.msix` (32.5 MB) |

All three are **Builds only**. No package has been deployed to a PC or to an Xbox.

### 3.1 Environment defects that had to be fixed (no source edits)

1. **VS-bundled CMake 3.31 cannot target UWP on this machine.**
   Its WindowsStore check (`cmSelectWindowsStoreToolset`) asks the VS Installer API for a component
   whose id starts with `Microsoft.VisualStudio.Component.Windows10SDK`. This VS registers
   `Microsoft.VisualStudio.Component.Windows11SDK.22621` and `.26100`, so CMake concluded no UWP
   SDK was installed and failed with *"A Windows Store component with CMake requires both the
   Windows Desktop SDK as well as the Windows Store '…' SDK"*. All three ports failed this way.
   CMake 4.3 added `Win11SDKComponent` matching (verified in its `cmVSSetupHelper.cxx`), so the
   builds use CMake 4.3.2. **This is a hard requirement for the scripted build.**
2. **Cemu's vendored vcpkg had no git history.** `vcpkg.json` pins
   `builtin-baseline: f0fb3ddb…`, which vcpkg resolves with `git show`; without `.git` it failed
   with *"failed to git show versions/baseline.json"*. Fixed by `git init` + fetching that single
   commit into `dependencies/vcpkg` (dependency repair only).
3. **No Python.** `spirv-tools` (built by Azahar) requires a real interpreter; the only
   `python.exe` was the Microsoft Store stub. Installed Python 3.12 user-scope and passed
   `-DPython3_EXECUTABLE`.
4. **MSB3821 on Dolphin's packaging step.** `GenerateResource` rejected
   `Externals/FFmpeg-uwp/bin/*.dll` as "from the Internet or Restricted zone". The files carry no
   `Zone.Identifier` stream and no directory on the path is marked, so this is the known MSB3821
   false positive (upstream dotnet/msbuild#15290 notes there is no supported opt-out). The failing
   target is `_GeneratePrisForPortableLibraries`, which builds `.pri` files for *managed portable
   libraries*; a native UWP app has none, so the build sets
   `AppxGeneratePrisForPortableLibrariesEnabled=false`.
5. MSYS path mangling turned MSBuild switches (`/m:4`, `/nologo`) into file paths; the driver no
   longer passes slash switches through bash.

### 3.2 Azahar required disabling four bundled dependencies

Its own CMake options, not source changes:

| Option | Reason |
| --- | --- |
| `ENABLE_CUBEB=OFF` | `externals/cubeb/src/cubeb_winmm.c` uses `waveOut`/`WAVEHDR`, which do not exist in the app container (`error C2061: ... 'WAVEHDR'`). |
| `ENABLE_LIBUSB=OFF` | libusb fails to compile for UWP (151 errors). It only backs physical GameCube adapters. |
| `ENABLE_OPENAL=OFF` | OpenAL's CMakeLists pins `CXX_STANDARD 17`, so its objects carry `_COROUTINE_ABI=1` while `citra_uwp` (C++20) requires `2` → `LNK2038` under MSVC 14.44. |
| `CRYPTOPP_DISABLE_ASM=ON` | `ml64` cannot write `rdrand.asm` into the UWP intermediate path (`error A1000`). |

Audio is therefore SDL2 (`sdl2_sink`), which does build for UWP. This is a real functional
difference from the stock port and must be confirmed on Xbox in Phase 3.

---

## 4. Per-port technical profile

### Dolphin (GameCube + Wii)
- **Build**: CMake ≥ 3.25, C++23, VS generator. `WindowsStore` is detected by CMake and sets
  `DOLPHIN_UWP`, `_WIN32_WINNT=0x0A00`, and forces `ENABLE_QT=0`, `ENABLE_NOGUI=0`,
  `ENABLE_CLI_TOOL=0`, `ENABLE_TESTS=0`, `ENABLE_AUTOUPDATE=0`, `ENABLE_ANALYTICS=0`,
  `ENABLE_VULKAN=0`, `ENABLE_SDL=0`, `ENABLE_CUBEB=0`, `ENABLE_LLVM=0`.
- **Frontend**: `Source/Core/DolphinUWP` — a full native UWP shell (`App.cpp`, `EmulationSession`,
  `FrontendRenderer`, `GameLibrary`, settings pages, Page.appxmanifest). ImGui over DX11
  (`imgui_dx11` target).
- **Renderers**: D3D11 and D3D12 are both built; `DOLPHIN_UWP` branches exist in
  `VideoBackends/D3D`, `D3DCommon/SwapChain.cpp`, `D3D12/VideoBackend.cpp`, `DX12Context.cpp`.
  Vulkan is compiled out for UWP.
- **UWP shims present**: `Source/Core/Common/UWP/` (Device, FileSystem, Kernel32,
  MbedTLSEntropy, RootCertificates, SystemLibrary), `UWPAudioCapture`, `ControllerInterface/UWP`,
  `TAP_UWP`.
- **Dependencies**: 51 vendored `Externals` (all present, zero empty dirs) plus two vcpkg packages
  from `Source/Core/DolphinUWP/vcpkg.json`: `boost-asio`, `rapidjson` (triplet
  `x64-uwp-static-md`).
- **Manifest**: `TargetDeviceFamily` `Windows.Universal` **and** `Windows.Xbox` (min 10.0.19041),
  capabilities `internetClient`, `internetClientServer`, `privateNetworkClientServer`,
  `removableStorage`, `broadFileSystemAccess`, `expandedResources`, `microphone`.
  `expandedResources` is the Xbox Game-type memory opt-in.
- **License**: GPL-2.0-or-later (per-file SPDX; `LICENSES/` ships GPL-2.0-or-later, MIT, BSD-3-Clause,
  CC0-1.0). `COPYING` states the aggregate is GPLv3-compatible. The 2069 `GPL-2.0-only` hits in the
  tree are all inside `Externals/Qt`, which the UWP build does not compile or link.

### Azahar (Nintendo 3DS)
- **Build**: CMake ≥ 3.25, C++20. `WINDOWS_STORE` adds `src/citra_uwp` and force-includes
  `src/uwp/compat/uwp_compat.h` through `CMakeModules/UwpCompat.cmake`.
- **Frontend**: `src/citra_uwp` — ImGui frontend, `emu_window_uwp`, SDL2/WinRT entry point
  (`sdl_main_winrt.cpp`, compiled /ZW C++/CX).
- **Renderer**: OpenGL through **Mesa's UWP d3d12 driver** — `externals/uwp/mesa-uwp-26.1.3.zip`
  is extracted and `opengl32.dll`, `libgallium_wgl.dll`, `z-1.dll` and `dxil.dll` are staged next
  to the exe. Vulkan code is present but this is the working path.
- **JIT**: dynarmic with `uwp_compat_jit` (a separate static lib, deliberately not given the
  `<windows.h>` shim).
- **Dependencies**: vendored `externals/` (no empty dirs), prebuilt ffmpeg 7.1 under
  `externals/uwp/ffmpeg/7.1`, Mesa zip present, `dxil.dll` found in
  `Windows Kits/10/Redist/D3D/x64`.
- **Manifest**: only `Windows.Universal`, `MinVersion=10.0.26100.0`, no capabilities. **This needs
  work in packaging**: 26100 as a floor is above typical Xbox OS builds, and the host app's
  manifest (not this one) will govern, but it is a flag for Phase 3/6.
- **License**: GPL-3.0 (`LICENSE.txt` is the GPLv3 text). Most source headers still say
  "GPLv2 or any later version", which is compatible with GPLv3.

### Cemu (Wii U)
- **Build**: CMake ≥ 3.21, C++20, first-class `ENABLE_UWP=ON` which forces
  `CMAKE_SYSTEM_NAME WindowsStore`, `CMAKE_SYSTEM_VERSION 10.0`, min platform 10.0.19041.0 and the
  `x64-uwp-static` vcpkg triplet. UWP also forces `ENABLE_WXWIDGETS OFF`, so the wx GUI is not in
  the binary.
- **Frontend**: `src/uwp` target `CemuUwp`, Win32 `WIN32` executable packaged as `.msix` with a
  test certificate (`Cemu_0.2.6.7_Test`).
- **Renderer**: D3D12 only, with an extensive UWP-specific command processor
  (`src/Cafe/HW/Latte/Renderer/D3D12`), optional diagnostics flags
  (`CEMU_UWP_D3D12_DIAGNOSTICS`, `…_WORKLOAD_PROFILE`, `…_CORRECTNESS_TELEMETRY`,
  `CEMU_UWP_PERFORMANCE_EXPERIMENT`).
- **Dependencies**: vcpkg manifest pinned to baseline `f0fb3ddb…`: pugixml, zlib, zstd, libzip,
  rapidjson, boost (tokenizer, container, program-options, nowide, algorithm, functional, optional,
  signals2, asio, ptr-container, property-tree, static-string), fmt, libpng, glm, glslang,
  d3dx12, directx-dxc, d3d12-memory-allocator, curl (openssl), libusb, plus sdl3/wxwidgets/dbus
  which are excluded or unused under UWP. Prebuilt `dependencies/uwp/ffmpeg/6.0` DLLs present.
- **License**: MPL-2.0.

---

## 5. License audit

| Component | License | Notes |
| --- | --- | --- |
| Dolphin | GPL-2.0-or-later (aggregate GPLv3-compatible) | `COPYING` + per-file SPDX |
| Azahar | GPL-3.0 | `LICENSE.txt`; headers "GPLv2 or later" |
| Cemu | MPL-2.0 | file-level copyleft, no "Incompatible With Secondary Licenses" header in `LICENSE.txt` |

**Conclusion: no incompatibility.** Combined work shipped by FreeFlow Launchpad must be
GPLv3-compatible: GPL-2.0-or-later code can be used under GPLv3, and MPL-2.0 §3.3 explicitly
permits MPL files inside a GPLv3 "Larger Work" provided those files stay available under MPL too
(FSF license list; Mozilla MPL 2.0 FAQ Q14).

Obligations for Phase 6:
- Ship FreeFlow Launchpad under GPLv3 (the safest single outbound license for the aggregate).
- Provide complete corresponding source for the Dolphin and Azahar DLLs (including the build
  options in §3.2, since they change the resulting binary), and MPL source for the Cemu DLL with
  its notices intact.
- Keep every copyright header and `LICENSES/`/`LICENSE.txt` file; add the in-app Licenses screen
  and a source-offer/instructions page.
- Do not bundle games, keys, firmware/BIOS, or shader caches.

Dependency licenses that matter downstream: FFmpeg (LGPL/GPL depending on the prebuilt build —
must ship its `LICENSE.txt`, already staged by the ports), Mesa (MIT), cryptopp (BSL-1.0),
SDL2 (zlib), boost (BSL-1.0), OpenSSL (Apache-2.0, fine inside GPLv3), glslang (BSD/Apache mix),
libzip/zstd/libpng/pugixml/rapidjson (BSD/MIT/zlib).

---

## 6. Conflicts and risks

1. **Two UWP frontends already exist** (Dolphin's `DolphinUWP`, Azahar's `citra_uwp`, Cemu's
   `src/uwp`). They are the best available reference for JIT/audio/storage/swap-chain handling, but
   their UI, updater, launcher and library code must be removed per your requirement 2 — they are
   filesystem/library code we keep, plus a C ABI we add.
2. **Global state**: all three assume one emulator per process (window classes, D3D device globals,
   singleton config). Separate DLLs isolate symbols, but each DLL still expects to own the render
   target. The host owning the `SwapChainPanel` and passing a device/context down is the part of
   the interface most likely to need per-core adaptation.
3. **Azahar's chip is emulated as a fixed function pipeline through Mesa's d3d12 driver** — that
   adds a translation layer on Xbox and an extra DLL set to stage and keep license-clean.
4. **Cemu is by far the largest integration** (D3D12 command processor, shader pipeline) and its
   UWP target is already tuned for Xbox; it is the best candidate for Phase 3's last slot, as
   planned.
5. **Memory**: app type must be **Game** on Series S|X (~5 GB vs ~1 GB). Dolphin's manifest already
   declares `expandedResources`. The host must warn when free memory is too low.
6. **Azahar manifest min version 26100** will not install on Xbox OS builds below that; the host
   package manifest we author must target a realistic floor (19041+) and add `codeGeneration`,
   `removableStorage` and file-type associations.
7. **MSB3821 false positive** can reappear in our own packaging step; the workaround is a build
   property, not a file change.

---

## 7. Architecture adjustments after the audit

- Three DLLs, not four: `ff_core_dolphin.dll` serves GameCube and Wii.
- The C ABI gains one genuinely per-core field: an **attach-video-surface** call that takes the
  host-created swap-chain/device plus the panel size, because Dolphin/Cemu both want to own the
  swap chain and Azahar wants a GL surface from Mesa. Expect a small per-core "present" callback
  rather than a shared texture handoff for the first iteration.
- Cores must expose their own **settings enumeration** (name, type, allowed range, "requires
  restart") because the three ports' settings are already declarative inside their UWP frontends —
  that is the inventory Phase 4 will map, rather than inventing options.

---

## 8. What was *not* done (honest gaps)

- **Untested on Xbox** — no package deployed; no boot, no game, no controller input, no overlay.
- **Untested on PC as a running app** — UWP packages need deployment; nothing was launched.
- **A → library → B → library → A re-init matrix** — not run yet; it needs the host and the DLL
  ABI, i.e. Phases 2–3. Each port was only verified to build in isolation.
- **Settings screen inventory** — not yet enumerated file-by-file; deferred to Phase 4 as planned,
  with the note above that the settings metadata already exists in each frontend.
- Dolphin's 7 build warnings and Cemu's PRI263 resource warnings were not triaged; the PRI warnings
  concern localization resources, not code.

---

## 9. Recommendation

Proceed to Phase 1 (app shell, scanning, library) and Phase 2 (Dolphin as the first DLL), keeping
the exact configure lines from `tools/phase0/build.sh` as the pinned recipe for each core.
Requested decision: approve the GPLv3 outbound license for the combined app, and approve Azahar
shipping with SDL2 audio (Cubeb/OpenAL/libusb disabled) since that is the only configuration that
links under this toolset.
