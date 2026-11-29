#!/usr/bin/env bash
# Phase 0 audit driver: configure + build one emulator port unmodified for x64 UWP.
# Usage: tools/phase0/build.sh <dolphin|azahar|cemu>
set -uo pipefail

TARGET="${1:?usage: build.sh <dolphin|azahar|cemu>}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
LOGDIR="$ROOT/logs"
mkdir -p "$LOGDIR" "$ROOT/build"
LOG="$LOGDIR/phase0-$TARGET.log"
: >"$LOG"

say() { echo "$*" >>"$LOG"; }
stamp() { date '+%Y-%m-%d %H:%M:%S'; }

VCPKG="$ROOT/emulaters/Cemu-UWP-uwp-d3d12/dependencies/vcpkg"

# CMake 3.31 (bundled with VS 2022) cannot detect UWP on this machine: its WindowsStore
# check only matches Visual Studio components named Microsoft.VisualStudio.Component.Windows10SDK.*,
# while this VS registers Windows11SDK.22621/26100. CMake >= 4.3 accepts Windows11SDK components.
CMAKE="$ROOT/emulaters/Cemu-UWP-uwp-d3d12/dependencies/vcpkg/downloads/tools/cmake-4.3.2-windows/cmake-4.3.2-windows-x86_64/bin/cmake.exe"
if [ ! -x "$CMAKE" ]; then
  echo "missing CMake 4.3.2 at $CMAKE" >&2
  exit 3
fi

case "$TARGET" in
  dolphin)
    SRC="$ROOT/emulaters/dolphin-uwp-uwp"
    BUILDDIR="$ROOT/build/dolphin"
    TARGETNAME="dolphin-uwp"
    # The AppxPackage targets scan payload DLLs with GenerateResource to build .pri files for
    # portable libraries. On this machine that task raises MSB3821 (a known false positive when
    # no mark-of-the-web exists) for the FFmpeg DLLs. A native UWP app has no managed portable
    # libraries needing ResW, so the target is disabled rather than touching the files.
    export AppxGeneratePrisForPortableLibrariesEnabled=false
    CONFIG=(-DCMAKE_SYSTEM_NAME=WindowsStore -DCMAKE_SYSTEM_VERSION=10.0
            -DARCH=x86_64
            -DCMAKE_TOOLCHAIN_FILE="$VCPKG/scripts/buildsystems/vcpkg.cmake"
            -DVCPKG_CHAINLOAD_TOOLCHAIN_FILE="$SRC/CMake/DolphinToolchain.cmake"
            -DVCPKG_MANIFEST_DIR="$SRC/Source/Core/DolphinUWP"
            -DVCPKG_TARGET_TRIPLET=x64-uwp-static-md)
    ;;
  azahar)
    SRC="$ROOT/emulaters/Azahar-UWP-UWP"
    BUILDDIR="$ROOT/build/azahar"
    TARGETNAME="citra_uwp"
    PYEXE="$LOCALAPPDATA/Programs/Python/Python312/python.exe"
    # Disabled optional dependencies that do not compile for the UWP app container:
    #   cubeb  - its WinMM backend (cubeb_winmm.c) uses waveOut/WAVEHDR
    #   libusb - uses device APIs; it only backs physical GameCube adapters anyway
    #   OpenAL - pinned to C++17 by its own CMakeLists, so its objects carry _COROUTINE_ABI=1
    #            while citra_uwp is C++20 (_COROUTINE_ABI=2) -> LNK2038 with MSVC 14.44
    # Audio still comes from SDL2 (sdl2_sink), which builds for UWP here.
    # cryptopp's MASM file cannot be assembled into the UWP intermediate path, so ASM is off.
    CONFIG=(-DCMAKE_SYSTEM_NAME=WindowsStore -DCMAKE_SYSTEM_VERSION=10.0
            -DENABLE_QT=OFF -DENABLE_TESTS=OFF
            -DPython3_EXECUTABLE="$PYEXE"
            -DENABLE_CUBEB=OFF -DENABLE_LIBUSB=OFF -DENABLE_OPENAL=OFF
            -DCRYPTOPP_DISABLE_ASM=ON)
    ;;
  cemu)
    SRC="$ROOT/emulaters/Cemu-UWP-uwp-d3d12"
    BUILDDIR="$ROOT/build/cemu"
    TARGETNAME="CemuUwp"
    CONFIG=(-DENABLE_UWP=ON)
    ;;
  *) echo "unknown target: $TARGET" >&2; exit 2 ;;
esac

say "===== $TARGET : configure start $(stamp) ====="
say "cmake: $CMAKE"
"$CMAKE" -S "$SRC" -B "$BUILDDIR" -G "Visual Studio 17 2022" -A x64 \
  "${CONFIG[@]}" >>"$LOG" 2>&1
CFG_EXIT=$?
say "CONFIGURE_EXIT=$CFG_EXIT"
if [ "$CFG_EXIT" -ne 0 ]; then
  say "===== $TARGET : CONFIGURE FAILED $(stamp) ====="
  exit "$CFG_EXIT"
fi

say "===== $TARGET : build start $(stamp) target=$TARGETNAME ====="
"$CMAKE" --build "$BUILDDIR" --config Release --target "$TARGETNAME" >>"$LOG" 2>&1
BUILD_EXIT=$?
say "BUILD_EXIT=$BUILD_EXIT"
say "===== $TARGET : done $(stamp) ====="
exit "$BUILD_EXIT"
