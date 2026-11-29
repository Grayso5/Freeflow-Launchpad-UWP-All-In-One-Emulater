#!/usr/bin/env bash
# Phase 2 build: the Dolphin core DLL, then the host app with the core staged into its package.
# Usage: tools/phase2/build.sh [Release|Debug]
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
CONFIG="${1:-Release}"
LOG="$ROOT/logs/phase2-build.log"
mkdir -p "$ROOT/logs"
: >"$LOG"

CMAKE="$ROOT/emulaters/Cemu-UWP-uwp-d3d12/dependencies/vcpkg/downloads/tools/cmake-4.3.2-windows/cmake-4.3.2-windows-x86_64/bin/cmake.exe"
SRC="$ROOT/emulaters/dolphin-uwp-uwp"
VCPKG="$ROOT/emulaters/Cemu-UWP-uwp-d3d12/dependencies/vcpkg"
BUILD="$ROOT/build/dolphin"

if [ ! -x "$CMAKE" ]; then
  echo "missing CMake 4.3.2 at $CMAKE" >&2
  exit 3
fi

say() { echo "$*" | tee -a "$LOG"; }

# Same pinned configure line as tools/phase0/build.sh dolphin.
export AppxGeneratePrisForPortableLibrariesEnabled=false
if [ ! -f "$BUILD/CMakeCache.txt" ] || ! grep -q "ff_core_dolphin" "$BUILD/Source/Core/FFCore/ff_core_dolphin.vcxproj" 2>/dev/null; then
  say "===== configure $(date '+%H:%M:%S') ====="
  "$CMAKE" -S "$SRC" -B "$BUILD" -G "Visual Studio 17 2022" -A x64 \
    -DCMAKE_SYSTEM_NAME=WindowsStore -DCMAKE_SYSTEM_VERSION=10.0 -DARCH=x86_64 \
    -DCMAKE_TOOLCHAIN_FILE="$VCPKG/scripts/buildsystems/vcpkg.cmake" \
    -DVCPKG_CHAINLOAD_TOOLCHAIN_FILE="$SRC/CMake/DolphinToolchain.cmake" \
    -DVCPKG_MANIFEST_DIR="$SRC/Source/Core/DolphinUWP" \
    -DVCPKG_TARGET_TRIPLET=x64-uwp-static-md >>"$LOG" 2>&1 || {
      say "configure failed, see $LOG"; exit 1; }
fi

say "===== ff_core_dolphin $(date '+%H:%M:%S') ====="
"$CMAKE" --build "$BUILD" --config "$CONFIG" --target ff_core_dolphin >>"$LOG" 2>&1
CORE_EXIT=$?
say "CORE_BUILD_EXIT=$CORE_EXIT"
if [ "$CORE_EXIT" -ne 0 ]; then
  grep -E "error [A-Z]+[0-9]+|error LNK" "$LOG" | head -20
  exit "$CORE_EXIT"
fi

# Stage the core and everything it loads at runtime into the host package.
CORES="$ROOT/apps/FreeFlowLaunchpad/cores"
mkdir -p "$CORES"
cp -f "$BUILD/Binaries/ff_core_dolphin.dll" "$CORES/"
cp -f "$SRC/Externals/FFmpeg-uwp/bin/"*.dll "$CORES/" 2>/dev/null

# Dolphin resolves its Sys directory next to the executable.
SYS="$ROOT/apps/FreeFlowLaunchpad/Sys"
if [ ! -d "$SYS" ]; then
  cp -r "$SRC/Data/Sys" "$SYS"
  rm -rf "$SYS/Themes"
fi

say "===== host $(date '+%H:%M:%S') ====="
bash "$ROOT/tools/build-host.sh" "$CONFIG" >>"$LOG" 2>&1
HOST_EXIT=$?
say "HOST_BUILD_EXIT=$HOST_EXIT"
say "===== done $(date '+%H:%M:%S') ====="
exit "$HOST_EXIT"
